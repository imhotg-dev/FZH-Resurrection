// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <thread>
#include <utility>

#include <imgui.h>
#include <magic_enum/magic_enum.hpp>
#include "common/assert.h"
#include "common/logging/log.h"
#include "core/libraries/pad/pad.h"
#include "imgui/imgui_std.h"
#include "imgui/invitation_prompt_layer.h"
#include "input/scripted_input.h"
#include "msgdialog_ui.h"
#ifdef ENABLE_OPENXR_HOST
#include "core/vr/openxr_host.h"
#endif

using namespace ImGui;
using namespace Libraries::CommonDialog;
using namespace Libraries::MsgDialog;

static constexpr ImVec2 BUTTON_SIZE{100.0f, 30.0f};
static constexpr float PROGRESS_BAR_WIDTH{0.8f};

struct {
    int count = 0;
    const char* text1;
    const char* text2;
} static constexpr user_button_texts[] = {
    {1, "OK"},             // 0 OK
    {2, "Yes", "No"},      // 1 YESNO
    {0},                   // 2 NONE
    {2, "OK", "Cancel"},   // 3 OK_CANCEL
    {},                    // 4 !!NOP
    {1, "Wait"},           // 5 WAIT
    {2, "Wait", "Cancel"}, // 6 WAIT_CANCEL
    {2, "Yes", "No"},      // 7 YESNO_FOCUS_NO
    {2, "OK", "Cancel"},   // 8 OK_CANCEL_FOCUS_CANCEL
    {0xFF},                // 9 TWO_BUTTONS
};
static_assert(std::size(user_button_texts) == static_cast<int>(ButtonType::TWO_BUTTONS) + 1);

namespace {

std::atomic<u64> g_next_banner_id{0};

// The player cannot see the window's dialog in the headset: it is shown on the banner there.
// SHADPS4_DBG_MSG_BANNER=1 does the same without one, for tests.
bool BannerWanted() {
    static const bool forced = [] {
        const char* value = std::getenv("SHADPS4_DBG_MSG_BANNER");
        return value != nullptr && value[0] == '1';
    }();
#ifdef ENABLE_OPENXR_HOST
    if (Core::Vr::OpenXrHost::Instance().IsShowing()) {
        return true;
    }
#endif
    return forced;
}

struct UserButtons {
    int count;
    const char* text1;
    const char* text2;
};

UserButtons UserButtonsOf(const MsgDialogState::UserState& user) {
    if (user.type > ButtonType::TWO_BUTTONS) {
        return {0, nullptr, nullptr};
    }
    auto [count, text1, text2] = user_button_texts[static_cast<u32>(user.type)];
    if (count == 0xFF) {
        return {2, user.btn_param1.c_str(), user.btn_param2.c_str()};
    }
    return {count, text1, text2};
}

} // namespace

MsgDialogState::MsgDialogState(const OrbisParam& param) {
    this->mode = param.mode;
    switch (mode) {
    case MsgDialogMode::USER_MSG: {
        ASSERT(param.userMsgParam);
        const auto& v = *param.userMsgParam;
        auto state = UserState{
            .type = v.buttonType,
            .msg = std::string(v.msg),
        };
        if (v.buttonType == ButtonType::TWO_BUTTONS) {
            ASSERT(v.buttonsParam);
            state.btn_param1 = std::string(v.buttonsParam->msg1);
            state.btn_param2 = std::string(v.buttonsParam->msg2);
        }
        this->state = state;
    } break;
    case MsgDialogMode::PROGRESS_BAR: {
        ASSERT(param.progBarParam);
        const auto& v = *param.progBarParam;
        this->state = ProgressState{
            .type = v.barType,
            .msg = std::string(v.msg),
            .progress = 0,
        };
    } break;
    case MsgDialogMode::SYSTEM_MSG: {
        ASSERT(param.sysMsgParam);
        const auto& v = *param.sysMsgParam;
        this->state = SystemState{
            .type = v.sysMsgType,
        };
    } break;
    default:
        UNREACHABLE_MSG("Unknown dialog mode");
    }
}

MsgDialogState::MsgDialogState(UserState mode) {
    this->mode = MsgDialogMode::USER_MSG;
    this->state = mode;
}

MsgDialogState::MsgDialogState(ProgressState mode) {
    this->mode = MsgDialogMode::PROGRESS_BAR;
    this->state = mode;
}

MsgDialogState::MsgDialogState(SystemState mode) {
    this->mode = MsgDialogMode::SYSTEM_MSG;
    this->state = mode;
}

void MsgDialogUi::DrawUser() {
    const auto& [button_type, msg, btn_param1, btn_param2] =
        state->GetState<MsgDialogState::UserState>();
    const auto ws = GetWindowSize();
    if (!msg.empty()) {
        DrawCenteredText(&msg.front(), &msg.back() + 1,
                         GetContentRegionAvail() - ImVec2{0.0f, 15.0f + BUTTON_SIZE.y});
    }
    ASSERT(button_type <= ButtonType::TWO_BUTTONS);
    const auto [count, text1, text2] =
        UserButtonsOf(state->GetState<MsgDialogState::UserState>());
    const bool focus_first = button_type < ButtonType::YESNO_FOCUS_NO;
    SetCursorPos({
        ws.x / 2.0f - BUTTON_SIZE.x / 2.0f * static_cast<float>(count),
        ws.y - 10.0f - BUTTON_SIZE.y,
    });
    BeginGroup();
    if (count > 0) {
        // First button at the right, so we render the second button first
        if (count == 2) {
            PushID(2);
            if (Button(text2, BUTTON_SIZE)) {
                Choose(false);
            }
            if ((first_render || IsKeyPressed(ImGuiKey_GamepadFaceRight)) && !focus_first) {
                SetItemCurrentNavFocus();
            }
            PopID();
            SameLine();
        }
        PushID(1);
        if (Button(text1, BUTTON_SIZE)) {
            Choose(true);
        }
        if ((first_render || IsKeyPressed(ImGuiKey_GamepadFaceRight)) && focus_first) {
            SetItemCurrentNavFocus();
        }
        PopID();
        SameLine();
    }
    EndGroup();
}

void MsgDialogUi::DrawProgressBar() {
    const auto& [bar_type, msg, progress_bar_value] =
        state->GetState<MsgDialogState::ProgressState>();
    DrawCenteredText(msg.c_str());
    const auto ws = GetWindowSize();
    SetCursorPos({
        ws.x * ((1 - PROGRESS_BAR_WIDTH) / 2.0f),
        ws.y - 10.0f - BUTTON_SIZE.y,
    });
    const bool has_cancel = bar_type == ProgressBarType::PERCENTAGE_CANCEL;
    float bar_width = PROGRESS_BAR_WIDTH * ws.x;
    if (has_cancel) {
        bar_width -= BUTTON_SIZE.x - 10.0f;
    }
    BeginGroup();
    ProgressBar(static_cast<float>(progress_bar_value) / 100.0f, {bar_width, BUTTON_SIZE.y});
    if (has_cancel) {
        SameLine();
        if (Button("Cancel", BUTTON_SIZE)) {
            Choose(false);
        }
        if (first_render) {
            SetItemCurrentNavFocus();
        }
    }
    EndGroup();
}

struct {
    const char* text;
} static constexpr system_message_texts[] = {
    "No product available in the store.",            // TRC_EMPTY_STORE
    "PSN chat restriction.",                         // TRC_PSN_CHAT_RESTRICTION
    "User-generated Media restriction",              // TRC_PSN_UGC_RESTRICTION
    nullptr,                                         // !!NOP
    "Camera not connected.",                         // CAMERA_NOT_CONNECTED
    "Warning: profile picture and name are not set", // WARNING_PROFILE_PICTURE_AND_NAME_NOT_SHARED
};
static_assert(std::size(system_message_texts) ==
              static_cast<int>(SystemMessageType::WARNING_PROFILE_PICTURE_AND_NAME_NOT_SHARED) + 1);

static const char* SystemMessageText(SystemMessageType type) {
    if (type > SystemMessageType::WARNING_PROFILE_PICTURE_AND_NAME_NOT_SHARED) {
        return nullptr;
    }
    return system_message_texts[static_cast<u32>(type)].text;
}

void MsgDialogUi::DrawSystemMessage() {
    // TODO: Implement go to settings & user profile
    const auto& [msg_type] = state->GetState<MsgDialogState::SystemState>();
    ASSERT(msg_type <= SystemMessageType::WARNING_PROFILE_PICTURE_AND_NAME_NOT_SHARED);
    const char* msg = SystemMessageText(msg_type);
    DrawCenteredText(msg);
    const auto ws = GetWindowSize();
    SetCursorPos({
        ws.x / 2.0f - BUTTON_SIZE.x / 2.0f,
        ws.y - 10.0f - BUTTON_SIZE.y,
    });
    if (Button("OK", BUTTON_SIZE)) {
        Choose(true);
    }
    if (first_render) {
        SetItemCurrentNavFocus();
    }
}

bool MsgDialogUi::Choose(bool first) {
    switch (state->GetMode()) {
    case MsgDialogMode::USER_MSG: {
        const auto& user = state->GetState<MsgDialogState::UserState>();
        const int count = UserButtonsOf(user).count;
        if (first && count >= 1) {
            Finish(ButtonId::BUTTON1);
            return true;
        }
        if (first || count < 2) {
            return false;
        }
        switch (user.type) {
        case ButtonType::OK_CANCEL:
        case ButtonType::WAIT_CANCEL:
        case ButtonType::OK_CANCEL_FOCUS_CANCEL:
            Finish(ButtonId::INVALID, Result::USER_CANCELED);
            break;
        default:
            Finish(ButtonId::BUTTON2);
            break;
        }
        return true;
    }
    case MsgDialogMode::PROGRESS_BAR:
        if (!first && state->GetState<MsgDialogState::ProgressState>().type ==
                          ProgressBarType::PERCENTAGE_CANCEL) {
            Finish(ButtonId::INVALID, Result::USER_CANCELED);
            return true;
        }
        return false;
    case MsgDialogMode::SYSTEM_MSG:
        if (first) {
            Finish(ButtonId::OK);
            return true;
        }
        return false;
    }
    return false;
}

void MsgDialogUi::DrawOnBanner() {
    namespace Prompt = ImGui::InvitationPrompt;
    ImGui::InviteBanner::Message message;
    switch (state->GetMode()) {
    case MsgDialogMode::USER_MSG: {
        const auto& user = state->GetState<MsgDialogState::UserState>();
        const auto [count, text1, text2] = UserButtonsOf(user);
        message.text = user.msg;
        if (count >= 1) {
            message.accept_label = text1;
        }
        if (count >= 2) {
            message.decline_label = text2;
        }
        break;
    }
    case MsgDialogMode::PROGRESS_BAR: {
        const auto& progress = state->GetState<MsgDialogState::ProgressState>();
        message.text = progress.msg;
        message.progress = std::min(static_cast<float>(progress.progress) / 100.0f, 1.0f);
        if (progress.type == ProgressBarType::PERCENTAGE_CANCEL) {
            message.decline_label = "Cancel";
        }
        break;
    }
    case MsgDialogMode::SYSTEM_MSG: {
        const char* text =
            SystemMessageText(state->GetState<MsgDialogState::SystemState>().type);
        message.text = text != nullptr ? text : "";
        message.accept_label = "OK";
        break;
    }
    }
    Prompt::PresentMessage(banner_id, message);
    switch (Prompt::TakeMessageAnswer(banner_id)) {
    case ImGui::InviteBanner::Answer::Accept:
        Choose(true);
        break;
    case ImGui::InviteBanner::Answer::Decline:
        Choose(false);
        break;
    case ImGui::InviteBanner::Answer::None:
        break;
    }
}

MsgDialogUi::MsgDialogUi(MsgDialogState* state, Status* status, DialogResult* result)
    : state(state), status(status), result(result) {
    if (status && *status == Status::RUNNING) {
        first_render = true;
        banner_id = ++g_next_banner_id;
        AddLayer(this);
    }
}
MsgDialogUi::~MsgDialogUi() {
    Finish(ButtonId::INVALID);
}
MsgDialogUi::MsgDialogUi(MsgDialogUi&& other) noexcept
    : Layer(other), state(other.state), status(other.status), result(other.result),
      banner_id(other.banner_id), on_banner(other.on_banner), scripted_held(other.scripted_held) {
    other.state = nullptr;
    other.status = nullptr;
    other.result = nullptr;
    other.banner_id = 0;
}
MsgDialogUi& MsgDialogUi::operator=(MsgDialogUi other) {
    using std::swap;
    swap(state, other.state);
    swap(status, other.status);
    swap(result, other.result);
    swap(banner_id, other.banner_id);
    swap(on_banner, other.on_banner);
    swap(scripted_held, other.scripted_held);
    if (status && *status == Status::RUNNING) {
        first_render = true;
        AddLayer(this);
    }
    return *this;
}

void MsgDialogUi::Finish(ButtonId buttonId, Result r) {
    if (status && *status == Status::RUNNING) {
        LOG_INFO(Lib_MsgDlg, "finished{}: buttonId {}, result {}",
                 on_banner ? " on the banner" : "", static_cast<u32>(buttonId),
                 magic_enum::enum_name(r));
    }
    if (banner_id != 0) {
        ImGui::InvitationPrompt::EndMessage(banner_id);
    }
    if (result) {
        result->result = r;
        result->buttonId = buttonId;
    }
    if (status) {
        *status = Status::FINISHED;
    }
    state = nullptr;
    status = nullptr;
    result = nullptr;
    RemoveLayer(this);
}

void MsgDialogUi::Draw() {
    if (status == nullptr || *status != Status::RUNNING) {
        return;
    }
    on_banner = on_banner || BannerWanted();
    if (on_banner) {
        DrawOnBanner();
        first_render = false;
        return;
    }
    // A test's scripted pad: Cross is the first choice, Circle the other one.
    const u32 scripted = Input::ScriptedButtons();
    const u32 pressed = first_render ? 0 : scripted & ~scripted_held;
    scripted_held = scripted;
    using Buttons = Libraries::Pad::OrbisPadButtonDataOffset;
    if ((pressed & static_cast<u32>(Buttons::Cross)) != 0 && Choose(true)) {
        LOG_INFO(Lib_MsgDlg, "answered by the scripted pad (Cross)");
        return;
    }
    if ((pressed & static_cast<u32>(Buttons::Circle)) != 0 && Choose(false)) {
        LOG_INFO(Lib_MsgDlg, "answered by the scripted pad (Circle)");
        return;
    }
    const auto& io = GetIO();

    const ImVec2 window_size{
        std::min(io.DisplaySize.x, 500.0f),
        std::min(io.DisplaySize.y, 300.0f),
    };

    CentralizeNextWindow();
    SetNextWindowSize(window_size);
    SetNextWindowCollapsed(false);
    if (first_render || !io.NavActive) {
        SetNextWindowFocus();
    }
    KeepNavHighlight();
    if (Begin("Message Dialog##MessageDialog", nullptr,
              ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings)) {
        switch (state->GetMode()) {
        case MsgDialogMode::USER_MSG:
            DrawUser();
            break;
        case MsgDialogMode::PROGRESS_BAR:
            DrawProgressBar();
            break;
        case MsgDialogMode::SYSTEM_MSG:
            DrawSystemMessage();
            break;
        }
    }
    End();

    first_render = false;
}

DialogResult Libraries::MsgDialog::ShowMsgDialog(MsgDialogState p_state, bool block) {
    static DialogResult result{};
    static Status status;
    static MsgDialogUi dialog;
    static MsgDialogState state;
    dialog = MsgDialogUi{};
    status = Status::RUNNING;
    state = std::move(p_state);
    dialog = MsgDialogUi(&state, &status, &result);
    if (block) {
        while (status == Status::RUNNING) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    return result;
}
