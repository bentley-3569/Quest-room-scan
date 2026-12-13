#include "Player.h"

#include <cstring>

#include "Log.h"
#include "Math3D.h"

namespace {

constexpr const char* kTouchProfile = "/interaction_profiles/oculus/touch_controller";

XrPath ToPath(XrInstance instance, const char* path) {
    XrPath result = XR_NULL_PATH;
    xrStringToPath(instance, path, &result);
    return result;
}

}  // namespace

Player::~Player() {
    shutdown();
}

bool Player::initialize(XrInstance instance, XrSession session, XrSpace referenceSpace) {
    instance_ = instance;
    session_ = session;
    referenceSpace_ = referenceSpace;

    headPose_ = XrPoseIdentity();
    left_ = Hand{};
    right_ = Hand{};
    left_.pose = XrPoseIdentity();
    right_.pose = XrPoseIdentity();

    if (!createActions()) {
        inputActive_ = false;
        return false;
    }

    // Action sets must be attached while the session is still idle.
    XrSessionActionSetsAttachInfo attachInfo{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attachInfo.countActionSets = 1;
    attachInfo.actionSets = &actionSet_;
    const XrResult attachResult = xrAttachSessionActionSets(session_, &attachInfo);
    if (XR_FAILED(attachResult)) {
        LOGE("xrAttachSessionActionSets failed: %d", static_cast<int>(attachResult));
        inputActive_ = false;
        return false;
    }

    if (!createSpaces()) {
        inputActive_ = false;
        return false;
    }

    inputActive_ = true;
    LOGI("Controller input ready");
    return true;
}

bool Player::createActions() {
    XrActionSetCreateInfo actionSetInfo{XR_TYPE_ACTION_SET_CREATE_INFO};
    std::strncpy(actionSetInfo.actionSetName, "neon_room",
                 XR_MAX_ACTION_SET_NAME_SIZE - 1);
    std::strncpy(actionSetInfo.localizedActionSetName, "Neon Room",
                 XR_MAX_LOCALIZED_ACTION_SET_NAME_SIZE - 1);
    actionSetInfo.priority = 0;
    if (XR_FAILED(xrCreateActionSet(instance_, &actionSetInfo, &actionSet_))) {
        LOGE("xrCreateActionSet failed");
        return false;
    }

    leftHandPath_ = ToPath(instance_, "/user/hand/left");
    rightHandPath_ = ToPath(instance_, "/user/hand/right");

    auto createPoseAction = [this](const char* name, const char* localizedName, XrPath subaction,
                                   XrAction& action) {
        XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
        std::strncpy(info.actionName, name, XR_MAX_ACTION_NAME_SIZE - 1);
        std::strncpy(info.localizedActionName, localizedName,
                     XR_MAX_LOCALIZED_ACTION_NAME_SIZE - 1);
        info.actionType = XR_ACTION_TYPE_POSE_INPUT;
        info.countSubactionPaths = 1;
        info.subactionPaths = &subaction;
        return XR_SUCCEEDED(xrCreateAction(actionSet_, &info, &action));
    };

    auto createFloatAction = [this](const char* name, const char* localizedName, XrPath subaction,
                                    XrAction& action) {
        XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
        std::strncpy(info.actionName, name, XR_MAX_ACTION_NAME_SIZE - 1);
        std::strncpy(info.localizedActionName, localizedName,
                     XR_MAX_LOCALIZED_ACTION_NAME_SIZE - 1);
        info.actionType = XR_ACTION_TYPE_FLOAT_INPUT;
        info.countSubactionPaths = 1;
        info.subactionPaths = &subaction;
        return XR_SUCCEEDED(xrCreateAction(actionSet_, &info, &action));
    };

    if (!createPoseAction("aim_left", "Left aim pose", leftHandPath_, leftAimAction_) ||
        !createPoseAction("aim_right", "Right aim pose", rightHandPath_, rightAimAction_) ||
        !createFloatAction("trigger_left", "Left trigger", leftHandPath_, leftTriggerAction_) ||
        !createFloatAction("trigger_right", "Right trigger", rightHandPath_,
                           rightTriggerAction_)) {
        LOGE("xrCreateAction failed");
        return false;
    }

    // Oculus Touch controller bindings. Failure only means the profile is not
    // present (for example on a headset without tracked controllers).
    XrActionSuggestedBinding bindings[4] = {};
    bindings[0].action = leftAimAction_;
    bindings[0].binding = ToPath(instance_, "/user/hand/left/input/aim/pose");
    bindings[1].action = rightAimAction_;
    bindings[1].binding = ToPath(instance_, "/user/hand/right/input/aim/pose");
    bindings[2].action = leftTriggerAction_;
    bindings[2].binding = ToPath(instance_, "/user/hand/left/input/trigger/value");
    bindings[3].action = rightTriggerAction_;
    bindings[3].binding = ToPath(instance_, "/user/hand/right/input/trigger/value");

    XrInteractionProfileSuggestedBinding suggested{
        XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    suggested.interactionProfile = ToPath(instance_, kTouchProfile);
    suggested.suggestedBindings = bindings;
    suggested.countSuggestedBindings = 4;
    const XrResult suggestResult = xrSuggestInteractionProfileBindings(instance_, &suggested);
    if (XR_FAILED(suggestResult)) {
        LOGW("xrSuggestInteractionProfileBindings failed: %d", static_cast<int>(suggestResult));
    }

    return true;
}

bool Player::createSpaces() {
    auto createSpace = [this](XrAction action, XrPath subaction, XrSpace& space) {
        XrActionSpaceCreateInfo info{XR_TYPE_ACTION_SPACE_CREATE_INFO};
        info.action = action;
        info.subactionPath = subaction;
        info.poseInActionSpace = XrPoseIdentity();
        return XR_SUCCEEDED(xrCreateActionSpace(session_, &info, &space));
    };

    if (!createSpace(leftAimAction_, leftHandPath_, leftSpace_) ||
        !createSpace(rightAimAction_, rightHandPath_, rightSpace_)) {
        LOGE("xrCreateActionSpace failed");
        return false;
    }
    return true;
}

void Player::destroySpaces() {
    if (leftSpace_ != XR_NULL_HANDLE) {
        xrDestroySpace(leftSpace_);
        leftSpace_ = XR_NULL_HANDLE;
    }
    if (rightSpace_ != XR_NULL_HANDLE) {
        xrDestroySpace(rightSpace_);
        rightSpace_ = XR_NULL_HANDLE;
    }
}

void Player::shutdown() {
    destroySpaces();
    if (actionSet_ != XR_NULL_HANDLE) {
        xrDestroyActionSet(actionSet_);
        actionSet_ = XR_NULL_HANDLE;
    }
    leftAimAction_ = XR_NULL_HANDLE;
    rightAimAction_ = XR_NULL_HANDLE;
    leftTriggerAction_ = XR_NULL_HANDLE;
    rightTriggerAction_ = XR_NULL_HANDLE;
    instance_ = XR_NULL_HANDLE;
    session_ = XR_NULL_HANDLE;
    referenceSpace_ = XR_NULL_HANDLE;
    inputActive_ = false;
}

void Player::sync(XrTime displayTime) {
    if (!inputActive_ || session_ == XR_NULL_HANDLE) {
        return;
    }

    XrActiveActionSet activeActionSet{actionSet_, XR_NULL_PATH};
    XrActionsSyncInfo syncInfo{XR_TYPE_ACTIONS_SYNC_INFO};
    syncInfo.countActiveActionSets = 1;
    syncInfo.activeActionSets = &activeActionSet;
    if (XR_FAILED(xrSyncActions(session_, &syncInfo))) {
        return;
    }

    auto updateHand = [this, displayTime](XrAction poseAction, XrPath subaction,
                                          XrAction triggerAction, XrSpace space, Hand& hand) {
        XrActionStateGetInfo poseGetInfo{XR_TYPE_ACTION_STATE_GET_INFO};
        poseGetInfo.action = poseAction;
        poseGetInfo.subactionPath = subaction;

        XrActionStatePose poseState{XR_TYPE_ACTION_STATE_POSE};
        hand.poseValid = false;
        if (XR_SUCCEEDED(xrGetActionStatePose(session_, &poseGetInfo, &poseState)) &&
            poseState.isActive == XR_TRUE && space != XR_NULL_HANDLE) {
            XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};
            if (XR_SUCCEEDED(xrLocateSpace(space, referenceSpace_, displayTime, &location)) &&
                (location.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) != 0 &&
                (location.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT) != 0) {
                hand.pose = location.pose;
                hand.poseValid = true;
            }
        }

        XrActionStateGetInfo triggerGetInfo{XR_TYPE_ACTION_STATE_GET_INFO};
        triggerGetInfo.action = triggerAction;
        triggerGetInfo.subactionPath = subaction;

        XrActionStateFloat triggerState{XR_TYPE_ACTION_STATE_FLOAT};
        hand.trigger = 0.0f;
        hand.triggerPressed = false;
        if (XR_SUCCEEDED(xrGetActionStateFloat(session_, &triggerGetInfo, &triggerState)) &&
            triggerState.isActive == XR_TRUE) {
            hand.trigger = triggerState.currentState;
            hand.triggerPressed = triggerState.currentState > 0.5f;
        }
    };

    updateHand(leftAimAction_, leftHandPath_, leftTriggerAction_, leftSpace_, left_);
    updateHand(rightAimAction_, rightHandPath_, rightTriggerAction_, rightSpace_, right_);
}
