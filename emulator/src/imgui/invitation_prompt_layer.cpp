// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <imgui.h>

#include "common/logging/log.h"
#include "common/singleton.h"
#include "common/types.h"
#include "core/libraries/np/np_handler/np_handler.h"
#include "core/libraries/pad/pad.h"
#include "imgui/imgui_layer.h"
#include "imgui/invitation_prompt_layer.h"
#include "imgui/invite_banner.h"
#include "imgui/invite_xr_input.h"
#include "imgui/renderer/imgui_core.h"
#include "imgui/shadnet_notifications_layer.h"
#include "input/controller.h"

namespace ImGui::InvitationPrompt {

namespace {

using ImGui::InviteBanner::Answer;

enum class State {
    Waiting,  // shown, awaiting user choice
    InFlight, // Accept/Decline running on a worker thread; buttons disabled
};

struct Prompt {
    s32 user_id;
    std::string invitation_id;
    std::string session_id;
    std::string from_npid;
    State state = State::Waiting;
    bool fake = false;
    bool announced = false;
};

constexpr std::size_t kMaxPrompts = 4;    // oldest dropped beyond this
constexpr float kFocusHoldSeconds = 0.6f; // hold Share/Back this long to focus the prompt

std::mutex g_mutex;
std::deque<Prompt> g_prompts;

bool g_focused = false;
bool g_capture_held = false;
float g_back_held_secs = 0.0f;
std::atomic<bool> g_registered{false};

// SHADPS4_DBG_INVITE_AUTO=<seconds>: for unattended tests, that long after a prompt appears its
// Accept is pressed (same variable as the invitation dialog's auto Send/Accept); with
// "<seconds>,decline" Decline is, here.
float DbgInviteAutoDelay() {
    static const float delay = [] {
        const char* value = std::getenv("SHADPS4_DBG_INVITE_AUTO");
        return value != nullptr ? std::strtof(value, nullptr) : -1.0f;
    }();
    return delay;
}
bool DbgInviteAutoHas(const char* word) {
    const char* value = std::getenv("SHADPS4_DBG_INVITE_AUTO");
    return value != nullptr && std::strstr(value, word) != nullptr;
}
bool DbgInviteAutoDeclines() {
    static const bool declines = DbgInviteAutoHas("decline");
    return declines;
}
// "<seconds>,focus": the banner is focused instead of answered, as holding Share would.
bool DbgInviteAutoFocuses() {
    static const bool focuses = DbgInviteAutoHas("focus");
    return focuses;
}
double g_shown_at = -1.0;
double g_auto_focused_at = -1.0;
// A focus that is never answered must not hold the game's buttons for good.
constexpr double kMaxFocusSeconds = 20.0;
double g_focus_since = -1.0;
std::string g_shown_key;

// SHADPS4_DBG_INVITE_FAKE=<seconds>[,<name>]: an invitation from nobody, that many seconds after
// the start and again every 20 s while none is on show; answering it only shows the outcome.
struct Fake {
    float first = -1.0f;
    std::string name = "Player1";
};
const Fake& DbgInviteFake() {
    static const Fake fake = [] {
        Fake f;
        if (const char* value = std::getenv("SHADPS4_DBG_INVITE_FAKE"); value != nullptr) {
            f.first = std::strtof(value, nullptr);
            if (const char* comma = std::strchr(value, ','); comma != nullptr && comma[1] != '\0') {
                f.name = comma + 1;
            }
        }
        return f;
    }();
    return fake;
}
constexpr const char* kFakeId = "fake-invitation";
constexpr float kFakeEvery = 20.0f;
const auto g_start = std::chrono::steady_clock::now();
float g_next_fake = -1.0f;

struct Offer {
    ImGui::InviteBanner::Picker picker;
    ImGui::InviteBanner::Picker shown;
    std::shared_ptr<FriendOffer> result;
    std::string key;
    double shown_at = 0.0;
    bool started = false;
    bool withdrawn = false;
    u32 pad_held = 0;
    // The way the stick or D-pad holds the highlight (-1 up, 1 down), and when it moves again.
    int held_way = 0;
    double next_move = 0.0;
    // SHADPS4_DBG_INVITE_AUTO: 0 nothing done yet, 1 friends checked, 2 sent.
    int auto_step = 0;
};
std::optional<Offer> g_offer;

struct MessageOnShow {
    u64 id = 0;
    ImGui::InviteBanner::Message message;
    ImGui::InviteBanner::Message shown;
    bool started = false;
    bool ended = false;
    u32 pad_held = 0;
};
std::optional<MessageOnShow> g_message;
u64 g_message_ended = 0;
struct MessageAnswer {
    u64 id = 0;
    Answer answer = Answer::None;
};
MessageAnswer g_message_answer;
bool g_message_capture = false;
// The pad buttons that answered the message: the game gets the pad back once they are let go,
// so that it never sees the rest of that press.
u32 g_release_after = 0;

class InvitationPromptUI final : public ImGui::Layer {
public:
    void Draw() override;
    bool ShouldKeepDrawing() override {
        std::lock_guard lock(g_mutex);
        return !g_prompts.empty() || g_offer.has_value() || g_message.has_value() ||
               ImGui::InviteBanner::IsActive();
    }
};

InvitationPromptUI g_layer;

void SetState(const std::string& invitation_id, State state) {
    std::lock_guard lock(g_mutex);
    for (auto& p : g_prompts) {
        if (p.invitation_id == invitation_id) {
            p.state = state;
        }
    }
}

void Remove(const std::string& invitation_id) {
    std::lock_guard lock(g_mutex);
    g_prompts.erase(
        std::remove_if(g_prompts.begin(), g_prompts.end(),
                       [&](const Prompt& p) { return p.invitation_id == invitation_id; }),
        g_prompts.end());
}

void PushPrompt(Prompt prompt) {
    std::lock_guard lock(g_mutex);
    // A re-sent invite replaces the older prompt rather than stacking a duplicate.
    g_prompts.erase(
        std::remove_if(g_prompts.begin(), g_prompts.end(),
                       [&](const Prompt& p) { return p.invitation_id == prompt.invitation_id; }),
        g_prompts.end());
    g_prompts.push_back(std::move(prompt));
    while (g_prompts.size() > kMaxPrompts) {
        g_prompts.pop_front();
    }
}

void MaybeRaiseFake() {
    const Fake& fake = DbgInviteFake();
    if (fake.first < 0.0f) {
        return;
    }
    const float now =
        std::chrono::duration<float>(std::chrono::steady_clock::now() - g_start).count();
    if (g_next_fake < 0.0f) {
        g_next_fake = fake.first;
    }
    if (now < g_next_fake) {
        return;
    }
    g_next_fake = now + kFakeEvery;
    if (ImGui::InviteBanner::IsActive()) {
        return;
    }
    LOG_INFO(ImGui, "SHADPS4_DBG_INVITE_FAKE: a fake invitation from {} at {:.1f} s", fake.name,
             now);
    Prompt prompt{0, kFakeId, "", fake.name};
    prompt.fake = true;
    PushPrompt(std::move(prompt));
}

// Accept/Decline hit the shadNet server (blocking HTTP inside NpHandler), so they run on a
// detached worker thread rather than the render thread. The prompt is marked InFlight until the
// worker finishes, then removed,the outcome is surfaced as a shadNet toast.
void RunAccept(Prompt prompt) {
    SetState(prompt.invitation_id, State::InFlight);
    std::thread([prompt = std::move(prompt)] {
        const bool ok = Libraries::Np::NpHandler::GetInstance().AcceptSessionInvitation(
            prompt.user_id, prompt.invitation_id);
        Remove(prompt.invitation_id);
        if (ok) {
            ImGui::ShadNetNotify::Push(ImGui::ShadNetNotify::Kind::Info,
                                       "Accepted " + prompt.from_npid +
                                           "'s invitation, joining session");
        } else {
            ImGui::ShadNetNotify::Push(ImGui::ShadNetNotify::Kind::Info,
                                       "Could not accept " + prompt.from_npid +
                                           "'s invitation (expired or already used)");
        }
    }).detach();
}

void RunDecline(Prompt prompt) {
    SetState(prompt.invitation_id, State::InFlight);
    std::thread([prompt = std::move(prompt)] {
        Libraries::Np::NpHandler::GetInstance().DeclineSessionInvitation(prompt.user_id,
                                                                         prompt.invitation_id);
        Remove(prompt.invitation_id);
    }).detach();
}

void SetFocused(bool focused) {
    if (g_focused == focused) {
        return;
    }
    g_focused = focused;
    if (focused && !g_capture_held) {
        ImGui::Core::AcquireGamepadInputCapture();
        g_capture_held = true;
    } else if (!focused && g_capture_held) {
        ImGui::Core::ReleaseGamepadInputCapture();
        g_capture_held = false;
    }
}

void Respond(const Prompt& prompt, Answer answer) {
    LOG_INFO(ImGui, "Invitation from {}: {}{}", prompt.from_npid,
             answer == Answer::Accept ? "accepted" : "declined", prompt.fake ? " (fake)" : "");
    ImGui::InviteBanner::ShowResult(answer);
    SetFocused(false);
    ImGui::InviteXrInput::Unfocus();
    if (prompt.fake) {
        Remove(prompt.invitation_id);
    } else if (answer == Answer::Accept) {
        RunAccept(prompt);
    } else {
        RunDecline(prompt);
    }
}

void SetMessageCapture(bool capture) {
    if (g_message_capture == capture) {
        return;
    }
    g_message_capture = capture;
    if (capture) {
        ImGui::Core::AcquireGamepadInputCapture();
    } else {
        ImGui::Core::ReleaseGamepadInputCapture();
    }
}

// The first pad as the game would read it: the PC's gamepad, the keyboard, or a test's script.
u32 PadButtons() {
    const auto* controllers = Common::Singleton<Input::GameControllers>::Instance();
    return static_cast<u32>((*controllers)[0]->HeldButtons());
}

// Runs the game's message dialog while there is one, in place of everything else. True while
// it runs.
bool DrawMessage() {
    namespace XrInput = ImGui::InviteXrInput;
    using Buttons = Libraries::Pad::OrbisPadButtonDataOffset;
    constexpr u32 Cross = static_cast<u32>(Buttons::Cross);
    constexpr u32 Circle = static_cast<u32>(Buttons::Circle);
    std::unique_lock lock(g_mutex);
    const u32 held = PadButtons();
    if (g_release_after != 0 && (held & g_release_after) == 0) {
        g_release_after = 0;
    }
    if (!g_message) {
        if (g_release_after == 0) {
            SetMessageCapture(false);
        }
        return false;
    }
    MessageOnShow& m = *g_message;
    const std::string key = "message:" + std::to_string(m.id);
    const bool can_accept = !m.message.accept_label.empty();
    const bool can_decline = !m.message.decline_label.empty();
    const auto close = [&] {
        if (ImGui::InviteBanner::OfferedKey() == key) {
            ImGui::InviteBanner::Leave();
        }
        XrInput::Unfocus();
        XrInput::Publish(false, false);
        g_message.reset();
        if (g_release_after == 0) {
            SetMessageCapture(false);
        }
    };
    if (m.ended) {
        LOG_INFO(ImGui, "Message banner: closed by the game");
        close();
        return true;
    }
    if (!m.started) {
        m.started = true;
        m.pad_held = held;
        const std::string on_show = ImGui::InviteBanner::OfferedKey();
        for (auto& p : g_prompts) {
            if (p.invitation_id == on_show && p.state == State::Waiting) {
                p.announced = false;
                LOG_INFO(ImGui, "Invitation from {}: gives way to a message of the game, "
                                "announced again after it",
                         p.from_npid);
            }
        }
        if (can_accept || can_decline) {
            SetMessageCapture(true);
        }
    }
    if (ImGui::InviteBanner::OfferedKey() != key) {
        ImGui::InviteBanner::ShowMessage(key, m.message);
        m.shown = m.message;
    } else if (!(m.shown == m.message)) {
        ImGui::InviteBanner::UpdateMessage(m.message);
        m.shown = m.message;
    }
    XrInput::Publish(false, false);
    if (can_accept || can_decline) {
        // Also after a B where there is nothing to decline, which lets the banner go.
        XrInput::Focus();
    }

    Answer answer = Answer::None;
    u32 by_pad = 0;
    for (XrInput::Event event; (event = XrInput::Take()) != XrInput::Event::None;) {
        if (event == XrInput::Event::Accept) {
            answer = Answer::Accept;
        } else if (event == XrInput::Event::Decline) {
            answer = Answer::Decline;
        }
    }
    const u32 pressed = held & ~m.pad_held;
    m.pad_held = held;
    // The headset's controllers answer with A and B; their other buttons play the pad too.
    if (answer == Answer::None && !XrInput::Active()) {
        if ((pressed & Cross) != 0) {
            answer = Answer::Accept;
            by_pad = Cross;
        } else if ((pressed & Circle) != 0) {
            answer = Answer::Decline;
            by_pad = Circle;
        }
    }
    ImGui::InviteBanner::SetFocused(can_accept || can_decline);
    ImGui::InviteBanner::SetXrHints(XrInput::Active());
    if (const Answer clicked = ImGui::InviteBanner::DrawDesktop(); clicked != Answer::None) {
        answer = clicked;
        by_pad = 0;
    }
    if ((answer == Answer::Accept && !can_accept) || (answer == Answer::Decline && !can_decline)) {
        answer = Answer::None;
    }
    if (answer != Answer::None) {
        LOG_INFO(ImGui, "Message banner: answered {} ({})",
                 answer == Answer::Accept ? m.message.accept_label : m.message.decline_label,
                 by_pad != 0 ? (by_pad == Cross ? "Cross" : "Circle")
                 : XrInput::Active() ? (answer == Answer::Accept ? "A" : "B")
                                     : "clicked");
        g_message_answer = MessageAnswer{m.id, answer};
        g_message_ended = std::max(g_message_ended, m.id);
        g_release_after = by_pad;
        close();
    }
    return true;
}

// The friends SHADPS4_DBG_INVITE_TO names (online IDs, separated by commas), or the first one.
std::vector<std::string> DbgInviteTo() {
    std::vector<std::string> names;
    if (const char* to = std::getenv("SHADPS4_DBG_INVITE_TO"); to != nullptr) {
        std::string list = to;
        for (std::size_t at = 0; at <= list.size();) {
            const std::size_t comma = std::min(list.find(',', at), list.size());
            if (comma > at) {
                names.push_back(list.substr(at, comma - at));
            }
            at = comma + 1;
        }
    }
    return names;
}

std::size_t CheckedCount(const ImGui::InviteBanner::Picker& p) {
    return static_cast<std::size_t>(
        std::count_if(p.friends.begin(), p.friends.end(), [](const auto& f) { return f.checked; }));
}

void MoveHighlight(ImGui::InviteBanner::Picker& p, int way) {
    const std::size_t last = p.friends.size();
    if (way < 0 && p.highlight > 0) {
        --p.highlight;
    } else if (way > 0 && p.highlight < last) {
        ++p.highlight;
    }
    const std::size_t visible = std::clamp<std::size_t>(last, 1, ImGui::InviteBanner::PickerRows);
    if (p.highlight < last) {
        if (p.highlight < p.top) {
            p.top = p.highlight;
        } else if (p.highlight >= p.top + visible) {
            p.top = p.highlight + 1 - visible;
        }
    }
}

// Runs the friend picker while there is one, in place of the invitations. True while it runs.
bool DrawOffer() {
    namespace XrInput = ImGui::InviteXrInput;
    using Buttons = Libraries::Pad::OrbisPadButtonDataOffset;
    constexpr u32 Cross = static_cast<u32>(Buttons::Cross);
    constexpr u32 Circle = static_cast<u32>(Buttons::Circle);
    constexpr u32 Up = static_cast<u32>(Buttons::Up);
    constexpr u32 Down = static_cast<u32>(Buttons::Down);
    std::unique_lock lock(g_mutex);
    if (!g_offer) {
        return false;
    }
    Offer& o = *g_offer;
    auto& p = o.picker;
    const auto finish = [&](FriendOffer::Outcome outcome) {
        ImGui::InviteBanner::Leave();
        SetFocused(false);
        XrInput::Unfocus();
        XrInput::Publish(false, false);
        if (outcome == FriendOffer::Outcome::Chosen) {
            std::string names;
            for (const auto& f : p.friends) {
                if (f.checked) {
                    o.result->chosen.push_back(f.online_id);
                    names += (names.empty() ? "" : ", ") + f.online_id;
                }
            }
            LOG_INFO(ImGui, "Invitation picker: sends to {} ({})", o.result->chosen.size(),
                     names);
        } else {
            LOG_INFO(ImGui, "Invitation picker: closed without sending");
        }
        o.result->outcome.store(outcome, std::memory_order_release);
        g_offer.reset();
    };
    if (o.withdrawn) {
        finish(FriendOffer::Outcome::Cancelled);
        return true;
    }
    const u32 held = PadButtons();
    const double now = ImGui::GetTime();
    if (!o.started) {
        o.started = true;
        o.key = "picker";
        o.pad_held = held;
        o.shown_at = now;
        ImGui::InviteBanner::ShowPicker(o.key, p);
        o.shown = p;
        SetFocused(true);
        XrInput::Focus();
    }
    XrInput::Publish(true, false);

    // Read before the answers: A and B let the banner go as they are pressed, Menu alone does
    // not answer.
    const bool let_go = XrInput::Active() && !XrInput::Focused();
    bool accept = false;
    bool give_up = false;
    for (XrInput::Event event; (event = XrInput::Take()) != XrInput::Event::None;) {
        if (event == XrInput::Event::Accept) {
            accept = true;
        } else if (event == XrInput::Event::Decline) {
            give_up = true;
        }
    }
    if (accept) {
        // A lets the banner go, as it does an invitation: the picker stays.
        XrInput::Focus();
    } else if (let_go && !give_up) {
        // Menu.
        give_up = true;
    }
    const u32 pressed = held & ~o.pad_held;
    o.pad_held = held;
    if (!XrInput::Active()) {
        accept = accept || (pressed & Cross) != 0;
        give_up = give_up || (pressed & Circle) != 0;
    }
    if (ImGui::InviteBanner::OfferedKey() != o.key || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        give_up = true;
    }

    const auto* controllers = Common::Singleton<Input::GameControllers>::Instance();
    const auto stick = [&](Input::Axis axis) { return (*controllers)[0]->HeldAxis(axis); };
    int way = 0;
    if ((held & Up) != 0 || stick(Input::Axis::LeftY) < 64 || stick(Input::Axis::RightY) < 64) {
        way = -1;
    } else if ((held & Down) != 0 || stick(Input::Axis::LeftY) > 192 ||
               stick(Input::Axis::RightY) > 192) {
        way = 1;
    }
    if (way != o.held_way) {
        o.held_way = way;
        if (way != 0) {
            MoveHighlight(p, way);
            o.next_move = now + 0.4;
        }
    } else if (way != 0 && now >= o.next_move) {
        MoveHighlight(p, way);
        o.next_move = now + 0.15;
    }

    ImGui::InviteBanner::SetFocused(true);
    ImGui::InviteBanner::SetXrHints(XrInput::Active());
    if (!(p == o.shown)) {
        ImGui::InviteBanner::UpdatePicker(p);
        o.shown = p;
    }
    int clicked_row = -1;
    ImGui::InviteBanner::DrawDesktop(&clicked_row);
    if (clicked_row >= 0) {
        p.highlight = static_cast<std::size_t>(clicked_row);
        accept = true;
    }

    if (DbgInviteAutoDelay() >= 0.0f && o.auto_step < 2 &&
        now - o.shown_at >= DbgInviteAutoDelay() + 1.5 * o.auto_step) {
        if (o.auto_step == 0) {
            const auto names = DbgInviteTo();
            for (auto& f : p.friends) {
                const bool named = names.empty()
                                       ? &f == &p.friends.front()
                                       : std::find(names.begin(), names.end(), f.online_id) !=
                                             names.end();
                if (named && !f.checked && CheckedCount(p) < p.limit) {
                    f.checked = true;
                }
            }
            p.highlight = p.friends.size();
            LOG_INFO(ImGui, "SHADPS4_DBG_INVITE_AUTO: {} friend(s) checked on the picker",
                     CheckedCount(p));
        } else {
            accept = true;
            p.highlight = p.friends.size();
        }
        ++o.auto_step;
    }

    if (give_up) {
        finish(FriendOffer::Outcome::Cancelled);
        return true;
    }
    if (accept) {
        if (p.highlight >= p.friends.size()) {
            if (CheckedCount(p) > 0) {
                finish(FriendOffer::Outcome::Chosen);
                return true;
            }
        } else {
            auto& f = p.friends[p.highlight];
            if (f.checked) {
                f.checked = false;
            } else if (CheckedCount(p) < p.limit) {
                f.checked = true;
            } else {
                LOG_INFO(ImGui, "Invitation picker: {} not checked, the limit of {} is reached",
                         f.online_id, p.limit);
            }
            LOG_INFO(ImGui, "Invitation picker: {} {} ({} of {})", f.online_id,
                     f.checked ? "checked" : "unchecked", CheckedCount(p), p.limit);
        }
        if (!(p == o.shown)) {
            ImGui::InviteBanner::UpdatePicker(p);
            o.shown = p;
        }
    }
    return true;
}

} // namespace

void PresentMessage(u64 id, const ImGui::InviteBanner::Message& message) {
    Register();
    std::lock_guard lock(g_mutex);
    if (id == 0 || id <= g_message_ended) {
        return;
    }
    if (!g_message || g_message->id != id) {
        g_message = MessageOnShow{.id = id, .message = message};
        return;
    }
    g_message->message = message;
}

ImGui::InviteBanner::Answer TakeMessageAnswer(u64 id) {
    std::lock_guard lock(g_mutex);
    if (g_message_answer.id != id) {
        return Answer::None;
    }
    const Answer answer = g_message_answer.answer;
    g_message_answer = MessageAnswer{};
    return answer;
}

void EndMessage(u64 id) {
    std::lock_guard lock(g_mutex);
    g_message_ended = std::max(g_message_ended, id);
    if (g_message && g_message->id == id) {
        g_message->ended = true;
    }
}

void OfferFriends(std::vector<OfferedFriend> friends, std::size_t limit,
                  std::shared_ptr<FriendOffer> offer) {
    if (friends.empty() || limit == 0) {
        offer->outcome.store(FriendOffer::Outcome::Cancelled, std::memory_order_release);
        return;
    }
    LOG_INFO(ImGui, "Invitation dialog, headset: offers {} friend(s) on the picker, up to {}",
             friends.size(), limit);
    std::lock_guard lock(g_mutex);
    if (g_offer) {
        g_offer->result->outcome.store(FriendOffer::Outcome::Cancelled,
                                       std::memory_order_release);
    }
    Offer o;
    o.result = std::move(offer);
    o.picker.limit = limit;
    for (auto& f : friends) {
        o.picker.friends.push_back({.online_id = std::move(f.online_id), .online = f.online});
    }
    g_offer = std::move(o);
}

void WithdrawOffer(const std::shared_ptr<FriendOffer>& offer) {
    std::lock_guard lock(g_mutex);
    if (g_offer && g_offer->result == offer) {
        g_offer->withdrawn = true;
    }
}

void Push(s32 user_id, std::string invitation_id, std::string session_id, std::string from_npid) {
    PushPrompt({user_id, std::move(invitation_id), std::move(session_id), std::move(from_npid)});
}

void Dismiss(const std::string& invitation_id) {
    Remove(invitation_id);
    if (ImGui::InviteBanner::OfferedKey() == invitation_id) {
        ImGui::InviteBanner::Leave();
    }
}

void Register() {
    if (!g_registered.exchange(true)) {
        ImGui::Layer::AddLayer(&g_layer);
    }
}

void RegisterForFakeInvites() {
    if (DbgInviteFake().first >= 0.0f) {
        Register();
    }
}

void Unregister() {
    SetFocused(false);
    {
        std::lock_guard lock(g_mutex);
        g_message.reset();
        g_release_after = 0;
        SetMessageCapture(false);
    }
    ImGui::InviteXrInput::Publish(false, false);
    ImGui::InviteXrInput::Unfocus();
    if (g_registered.exchange(false)) {
        ImGui::Layer::RemoveLayer(&g_layer);
    }
}

void InvitationPromptUI::Draw() {
    if (DrawMessage()) {
        return;
    }
    if (DrawOffer()) {
        return;
    }
    MaybeRaiseFake();

    // New invitations are announced one at a time, oldest first, each once the banner is free.
    const std::string on_show = ImGui::InviteBanner::OfferedKey();
    std::vector<Prompt> snapshot;
    std::optional<Prompt> fresh;
    {
        std::lock_guard lock(g_mutex);
        for (auto& p : g_prompts) {
            if (!p.announced) {
                if (on_show.empty() || on_show == p.invitation_id) {
                    p.announced = true;
                    fresh = p;
                }
                break;
            }
        }
        snapshot.assign(g_prompts.begin(), g_prompts.end());
    }
    if (fresh) {
        ImGui::InviteBanner::Show(fresh->invitation_id, fresh->from_npid, true);
    }
    const auto newest_waiting = [&]() -> const Prompt* {
        for (auto it = snapshot.rbegin(); it != snapshot.rend(); ++it) {
            if (it->state == State::Waiting) {
                return &*it;
            }
        }
        return nullptr;
    };

    namespace XrInput = ImGui::InviteXrInput;
    Answer xr_answer = Answer::None;
    for (XrInput::Event event; (event = XrInput::Take()) != XrInput::Event::None;) {
        if (event == XrInput::Event::Recall) {
            if (const Prompt* p = newest_waiting(); p != nullptr) {
                ImGui::InviteBanner::Show(p->invitation_id, p->from_npid, false);
            }
        } else {
            xr_answer = event == XrInput::Event::Accept ? Answer::Accept : Answer::Decline;
        }
    }

    const auto waiting = [&](const std::string& id) -> const Prompt* {
        for (const auto& p : snapshot) {
            if (p.invitation_id == id && p.state == State::Waiting) {
                return &p;
            }
        }
        return nullptr;
    };
    const std::string offered = ImGui::InviteBanner::OfferedKey();
    const Prompt* current = offered.empty() ? nullptr : waiting(offered);
    if (current == nullptr) {
        // Timed out or answered: the game has its buttons back, the invitation (if unanswered)
        // stays in the list for holding Share (or Menu twice on the headset) to bring back.
        SetFocused(false);
        XrInput::Unfocus();
    }
    XrInput::Publish(current != nullptr, current == nullptr && newest_waiting() != nullptr);
    if (offered != g_shown_key) {
        g_shown_key = offered;
        g_shown_at = ImGui::GetTime();
    }

    Answer answer = Answer::None;
    if (!g_focused) {
        if (ImGui::IsKeyDown(ImGuiKey_GamepadBack)) {
            g_back_held_secs += ImGui::GetIO().DeltaTime;
            if (g_back_held_secs >= kFocusHoldSeconds) {
                g_back_held_secs = 0.0f;
                if (current == nullptr) {
                    current = newest_waiting();
                    if (current != nullptr) {
                        ImGui::InviteBanner::Show(current->invitation_id, current->from_npid,
                                                  false);
                    }
                }
                if (current != nullptr) {
                    SetFocused(true);
                }
            }
        } else {
            g_back_held_secs = 0.0f;
        }
    } else if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false)) {
        answer = Answer::Accept;
    } else if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false)) {
        answer = Answer::Decline;
    } else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        SetFocused(false);
    }
    if (xr_answer != Answer::None) {
        answer = xr_answer;
    }
    if (!g_focused && !XrInput::Focused()) {
        g_focus_since = -1.0;
    } else if (g_focus_since < 0.0) {
        g_focus_since = ImGui::GetTime();
    } else if (ImGui::GetTime() - g_focus_since >= kMaxFocusSeconds) {
        LOG_INFO(ImGui, "Invitation: focused for {:.0f} s without an answer, let go",
                 kMaxFocusSeconds);
        SetFocused(false);
        XrInput::Unfocus();
        g_focus_since = -1.0;
    }
    ImGui::InviteBanner::SetFocused(g_focused || XrInput::Focused());
    ImGui::InviteBanner::SetXrHints(XrInput::Active());

    if (const Answer clicked = ImGui::InviteBanner::DrawDesktop(); clicked != Answer::None) {
        answer = clicked;
    }
    if (current != nullptr && answer == Answer::None && DbgInviteAutoDelay() >= 0.0f &&
        ImGui::GetTime() - g_shown_at >= DbgInviteAutoDelay()) {
        if (!DbgInviteAutoFocuses()) {
            answer = DbgInviteAutoDeclines() ? Answer::Decline : Answer::Accept;
        } else if (g_auto_focused_at != g_shown_at) {
            g_auto_focused_at = g_shown_at;
            SetFocused(true);
        }
    }
    if (current != nullptr && answer != Answer::None) {
        Respond(*current, answer);
    }
}

} // namespace ImGui::InvitationPrompt
