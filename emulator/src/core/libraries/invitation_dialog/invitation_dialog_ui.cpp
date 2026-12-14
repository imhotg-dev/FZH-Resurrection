// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cstdlib>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <imgui.h>

#include "common/logging/log.h"
#include "core/libraries/invitation_dialog/invitation_dialog.h"
#include "core/libraries/invitation_dialog/invitation_dialog_ui.h"
#include "core/libraries/net/net.h"
#include "core/libraries/network/http.h"
#include "core/libraries/network/ssl.h"
#include "core/libraries/np/np_handler/np_handler.h"
#include "core/libraries/np/np_web_api/np_web_api.h"
#include "core/libraries/system/commondialog.h"
#include "imgui/imgui_std.h"
#ifdef ENABLE_OPENXR_HOST
#include "core/vr/openxr_host.h"
#endif

static constexpr ImVec2 BUTTON_SIZE{130.0f, 30.0f};

namespace Libraries::InvitationDialog {

using CommonDialog::Result;
using CommonDialog::Status;

namespace {
// SHADPS4_DBG_INVITE_AUTO=<seconds>: for unattended tests, that long after the dialog opens it
// ticks the first friend and presses Send (SEND), or presses Accept on the first invitation (RECV).
float DbgInviteAutoDelay() {
    static const float delay = [] {
        const char* value = std::getenv("SHADPS4_DBG_INVITE_AUTO");
        return value != nullptr ? std::strtof(value, nullptr) : -1.0f;
    }();
    return delay;
}
double g_opened_at = 0.0;

// The player cannot see this dialog in the headset: the banner offers the friends there.
// SHADPS4_DBG_INVITE_BANNER=1 does the same without one, for tests.
bool HeadsetPicker() {
    static const bool forced = [] {
        const char* value = std::getenv("SHADPS4_DBG_INVITE_BANNER");
        return value != nullptr && value[0] == '1';
    }();
#ifdef ENABLE_OPENXR_HOST
    if (Core::Vr::OpenXrHost::Instance().IsShowing()) {
        return true;
    }
#endif
    return forced;
}
} // namespace

InvitationDialogUi::InvitationDialogUi(Status* status, DialogState* state)
    : status(status), state(state) {
    if (status && *status == Status::RUNNING) {
        first_render = true;
        AddLayer(this);
    }
}

InvitationDialogUi::~InvitationDialogUi() {
    Finish(Result::OK);
}

InvitationDialogUi::InvitationDialogUi(InvitationDialogUi&& other) noexcept
    : Layer(other), first_render(other.first_render), status(other.status), state(other.state),
      pending_accept(std::move(other.pending_accept)), pending_send(std::move(other.pending_send)),
      headset_picker(other.headset_picker), offer(std::move(other.offer)) {
    other.status = nullptr;
    other.state = nullptr;
}

InvitationDialogUi& InvitationDialogUi::operator=(InvitationDialogUi&& other) noexcept {
    first_render = other.first_render;
    status = other.status;
    state = other.state;
    pending_accept = std::move(other.pending_accept);
    pending_send = std::move(other.pending_send);
    headset_picker = other.headset_picker;
    offer = std::move(other.offer);
    other.status = nullptr;
    other.state = nullptr;
    if (status && *status == Status::RUNNING) {
        first_render = true;
        AddLayer(this);
    }
    return *this;
}

void InvitationDialogUi::Finish(Result result) {
    if (offer) {
        ImGui::InvitationPrompt::WithdrawOffer(offer);
        offer.reset();
    }
    if (state) {
        state->result = result;
    }
    if (status) {
        *status = Status::FINISHED;
    }
    status = nullptr;
    RemoveLayer(this);
}

// USERENABLE: the npids the user picked. USERDISABLE: the app-fixed list resolved at Open, online
// IDs (non-A) or account IDs (A); only one is set.
void InvitationDialogUi::StartSend(std::vector<std::string> sent_npids) {
    std::vector<std::string> to = sent_npids;
    for (const auto id : state->account_ids) {
        to.push_back(std::to_string(id));
    }
    auto pending = std::make_shared<PendingSend>();
    pending->sent_npids = std::move(sent_npids);
    pending->sent_account_ids = state->account_ids;
    pending_send = pending;
    const s32 uid = static_cast<s32>(state->user_id);
    const std::string session_id = state->session_id;
    const std::string message = state->message;
    std::thread([pending, uid, session_id, to, message]() {
        const bool ok = Libraries::Np::NpHandler::GetInstance().SendSessionInvitation(
            uid, session_id, to, message);
        pending->success.store(ok, std::memory_order_release);
        pending->done.store(true, std::memory_order_release);
    }).detach();
}

void InvitationDialogUi::Draw() {
    using namespace ImGui;
    if (pending_accept && pending_accept->done.load(std::memory_order_acquire)) {
        const bool ok = pending_accept->success.load(std::memory_order_acquire);
        const std::string finished_id = pending_accept->invitation_id;
        pending_accept.reset();
        if (status && *status == Status::RUNNING && state) {
            if (ok) {
                Finish(Result::OK);
                return;
            }
            const auto it =
                std::find_if(state->recv_invitations.begin(), state->recv_invitations.end(),
                             [&](const auto& p) { return p.invitation_id == finished_id; });
            if (it != state->recv_invitations.end()) {
                state->recv_invitations.erase(it);
            }
            state->recv_selected = state->recv_invitations.empty() ? -1 : 0;
            if (state->recv_invitations.empty()) {
                Finish(Result::USER_CANCELED);
                return;
            }
        }
    }
    if (pending_send && pending_send->done.load(std::memory_order_acquire)) {
        const bool ok = pending_send->success.load(std::memory_order_acquire);
        auto finished = std::move(pending_send);
        if (status && *status == Status::RUNNING && state) {
            if (ok) {
                state->sent_online_ids = std::move(finished->sent_npids);
                state->sent_account_ids = std::move(finished->sent_account_ids);
            }
            Finish(Result::OK);
            return;
        }
    }

    if (status == nullptr || *status != Status::RUNNING || state == nullptr) {
        return;
    }
    if (first_render) {
        g_opened_at = GetTime();
        headset_picker = state->mode == ORBIS_INVITATION_DIALOG_MODE_SEND &&
                         state->user_editable && HeadsetPicker();
    }
    if (headset_picker) {
        using Outcome = ImGui::InvitationPrompt::FriendOffer::Outcome;
        first_render = false;
        if (!offer && !pending_send) {
            const auto friends = Libraries::Np::NpHandler::GetInstance()
                                     .GetFriendList(static_cast<s32>(state->user_id))
                                     .friends;
            std::vector<ImGui::InvitationPrompt::OfferedFriend> offered;
            for (const bool online : {true, false}) {
                for (const auto& f : friends) {
                    if (f.online == online) {
                        offered.push_back({f.npid, f.online});
                    }
                }
            }
            if (offered.empty()) {
                LOG_INFO(Lib_InvitationDialog, "no friends to offer on the banner");
                Finish(Result::USER_CANCELED);
                return;
            }
            // The title's limit; none given, the most a result can report.
            const std::size_t limit =
                state->max_recipients == 0
                    ? std::size_t{ORBIS_INVITATION_DIALOG_ADDRESS_USER_LIST_MAX_SIZE}
                    : std::min<std::size_t>(state->max_recipients,
                                            ORBIS_INVITATION_DIALOG_ADDRESS_USER_LIST_MAX_SIZE);
            offer = std::make_shared<ImGui::InvitationPrompt::FriendOffer>();
            ImGui::InvitationPrompt::OfferFriends(std::move(offered), limit, offer);
        }
        if (offer) {
            const Outcome outcome = offer->outcome.load(std::memory_order_acquire);
            if (outcome == Outcome::Cancelled) {
                offer.reset();
                Finish(Result::USER_CANCELED);
            } else if (outcome == Outcome::Chosen) {
                std::vector<std::string> chosen = offer->chosen;
                offer.reset();
                StartSend(std::move(chosen));
            }
        }
        return;
    }
    const bool auto_press =
        DbgInviteAutoDelay() >= 0.0f && GetTime() - g_opened_at >= DbgInviteAutoDelay();
    const auto& io = GetIO();
    const ImVec2 window_size{
        std::min(io.DisplaySize.x, 500.0f),
        std::min(io.DisplaySize.y, 320.0f),
    };

    CentralizeNextWindow();
    SetNextWindowSize(window_size);
    SetNextWindowCollapsed(false);
    if (first_render || !io.NavActive) {
        SetNextWindowFocus();
    }
    KeepNavHighlight();
    if (Begin("Invitation Dialog##InvitationDialog", nullptr,
              ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings)) {
        DrawPrettyBackground();

        const bool send_mode = state->mode == ORBIS_INVITATION_DIALOG_MODE_SEND;
        SetWindowFontScale(1.3f);
        Text("%s", send_mode ? "Send Invitation" : "Invitations");
        SetWindowFontScale(1.0f);
        Separator();
        Spacing();

        if (send_mode) {
            if (!state->session_id.empty()) {
                TextWrapped("Session: %s", state->session_id.c_str());
            }
            if (state->user_editable) {
                TextWrapped("Select friends to invite:");
                auto& np = Libraries::Np::NpHandler::GetInstance();
                const auto friend_list = np.GetFriendList(static_cast<s32>(state->user_id));
                if (auto_press && state->selected_npids.empty() && !friend_list.friends.empty()) {
                    // SHADPS4_DBG_INVITE_TO=<online id> picks that friend instead of the first.
                    const char* to = std::getenv("SHADPS4_DBG_INVITE_TO");
                    std::string pick = friend_list.friends.front().npid;
                    for (const auto& f : friend_list.friends) {
                        if (to != nullptr && f.npid == to) {
                            pick = f.npid;
                        }
                    }
                    state->selected_npids.push_back(pick);
                }
                if (friend_list.friends.empty()) {
                    TextDisabled("No friends available. Add friends from the friends overlay.");
                } else {
                    SetNextItemWidth(-1.0f);
                    InputTextWithHint("##invitation_friend_filter", "Search friends",
                                      state->friend_filter, sizeof(state->friend_filter));
                    const auto to_lower = [](std::string v) {
                        std::transform(v.begin(), v.end(), v.begin(), [](unsigned char c) {
                            return static_cast<char>(std::tolower(c));
                        });
                        return v;
                    };
                    const std::string filter = to_lower(state->friend_filter);
                    if (BeginChild("##invitation_friends", ImVec2(0.0f, 120.0f), true)) {
                        auto& sel = state->selected_npids;
                        for (const auto& f : friend_list.friends) {
                            if (!filter.empty() &&
                                to_lower(f.npid).find(filter) == std::string::npos) {
                                continue; // filtered out of view; selection is unaffected
                            }
                            PushID(f.npid.c_str());
                            const auto it = std::find(sel.begin(), sel.end(), f.npid);
                            bool checked = it != sel.end();
                            const std::string label =
                                f.npid + (f.online ? " (online)" : " (offline)");
                            if (Checkbox(label.c_str(), &checked)) {
                                if (checked && it == sel.end()) {
                                    sel.push_back(f.npid);
                                } else if (!checked && it != sel.end()) {
                                    sel.erase(it);
                                }
                            }
                            PopID();
                        }
                    }
                    EndChild();
                }
            } else {
                // TODO ?
            }
            if (!state->message.empty()) {
                Spacing();
                TextWrapped("Message: %s", state->message.c_str());
            }
        } else {
            // RECV: list the pending invitations stashed by NpHandler; the user picks one.
            if (state->recv_invitations.empty()) {
                TextWrapped("You have no pending invitations.");
            } else {
                TextWrapped("You have %d pending invitation(s):",
                            static_cast<int>(state->recv_invitations.size()));
                Spacing();
                if (BeginChild("##pending_invitations", ImVec2(0.0f, 120.0f), true)) {
                    for (int i = 0; i < static_cast<int>(state->recv_invitations.size()); i++) {
                        PushID(i);
                        const auto& inv = state->recv_invitations[i];
                        const std::string label =
                            (inv.from_npid.empty() ? std::string("(unknown)") : inv.from_npid) +
                            " invited you to a game session.";
                        if (Selectable(label.c_str(), state->recv_selected == i)) {
                            state->recv_selected = i;
                        }
                        PopID();
                    }
                }
                EndChild();
                Spacing();
                TextDisabled("Accept to join the selected session, or decline to dismiss it.");
            }
        }

        const auto ws = GetWindowSize();
        const float y = ws.y - 10.0f - BUTTON_SIZE.y;

        if (send_mode) {
            const bool no_recipients = state->user_editable && state->selected_npids.empty();
            const bool busy = static_cast<bool>(pending_send);
            SetCursorPos({ws.x / 2.0f - BUTTON_SIZE.x - 10.0f, y});
            BeginDisabled(no_recipients || busy);
            if (Button(busy ? "Sending..." : "Send", BUTTON_SIZE) ||
                (auto_press && !no_recipients && !busy)) {
                if (state->user_editable) {
                    StartSend(state->selected_npids);
                } else {
                    std::vector<std::string> sent_npids;
                    for (const auto& oid : state->online_ids) {
                        size_t n = 0;
                        while (n < sizeof(oid.data) && oid.data[n] != '\0') {
                            n++;
                        }
                        sent_npids.emplace_back(oid.data, n);
                    }
                    StartSend(std::move(sent_npids));
                }
            }
            EndDisabled();
            if (first_render) {
                SetItemCurrentNavFocus();
            }
            SameLine();
            SetCursorPos({ws.x / 2.0f + 10.0f, y});
            BeginDisabled(busy);
            if (Button("Cancel", BUTTON_SIZE)) {
                Finish(Result::USER_CANCELED);
            }
            EndDisabled();
        } else {
            const bool no_selection =
                state->recv_selected < 0 ||
                state->recv_selected >= static_cast<int>(state->recv_invitations.size());
            const bool busy = static_cast<bool>(pending_accept);
            const float total_w = BUTTON_SIZE.x * 3.0f + 20.0f;
            float x = ws.x / 2.0f - total_w / 2.0f;
            SetCursorPos({x, y});
            BeginDisabled(no_selection || busy);
            if (Button(busy ? "Accepting..." : "Accept", BUTTON_SIZE) ||
                (auto_press && !no_selection && !busy)) {
                const auto& inv = state->recv_invitations[state->recv_selected];
                auto pending = std::make_shared<PendingAccept>();
                pending->invitation_id = inv.invitation_id;
                pending_accept = pending;
                const s32 uid = static_cast<s32>(state->user_id);
                std::thread([pending, uid]() {
                    const bool ok = Libraries::Np::NpHandler::GetInstance().AcceptSessionInvitation(
                        uid, pending->invitation_id);
                    pending->success.store(ok, std::memory_order_release);
                    pending->done.store(true, std::memory_order_release);
                }).detach();
            }
            EndDisabled();
            if (first_render && !no_selection) {
                SetItemCurrentNavFocus();
            }
            SameLine();
            x += BUTTON_SIZE.x + 10.0f;
            SetCursorPos({x, y});
            BeginDisabled(no_selection || busy);
            if (Button("Decline", BUTTON_SIZE)) {
                const auto& inv = state->recv_invitations[state->recv_selected];
                Libraries::Np::NpHandler::GetInstance().DeclineSessionInvitation(
                    static_cast<s32>(state->user_id), inv.invitation_id);
                state->recv_invitations.erase(state->recv_invitations.begin() +
                                              state->recv_selected);
                state->recv_selected = state->recv_invitations.empty() ? -1 : 0;
                if (state->recv_invitations.empty()) {
                    Finish(Result::USER_CANCELED);
                }
            }
            EndDisabled();
            SameLine();
            x += BUTTON_SIZE.x + 10.0f;
            SetCursorPos({x, y});
            BeginDisabled(busy);
            if (Button("Cancel", BUTTON_SIZE)) {
                Finish(Result::USER_CANCELED);
            }
            EndDisabled();
            if (first_render && no_selection) {
                SetItemCurrentNavFocus();
            }
        }
    }
    End();

    first_render = false;
}

} // namespace Libraries::InvitationDialog
