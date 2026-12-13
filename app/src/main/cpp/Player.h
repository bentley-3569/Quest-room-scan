#pragma once

// Player state: head pose plus the two controller poses and trigger values.
//
// Kept apart from rendering and room mesh loading so the next milestones can
// add a scanner ray (hand pose + trigger) and share poses over the network
// without touching the OpenGL or Scene code.

#include <openxr/openxr.h>

class Player {
public:
    struct Hand {
        XrPosef pose{};
        bool poseValid = false;
        float trigger = 0.0f;
        bool triggerPressed = false;
    };

    Player() = default;
    ~Player();

    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    // Creates the action set, the pose/trigger actions and the action spaces.
    // Must run before xrBeginSession (action sets attach while the session is idle).
    bool initialize(XrInstance instance, XrSession session, XrSpace referenceSpace);
    void shutdown();

    // Syncs the action states and locates the hand spaces. Call once per frame.
    void sync(XrTime displayTime);

    void setHeadPose(const XrPosef& pose) { headPose_ = pose; }

    const XrPosef& headPose() const { return headPose_; }
    const Hand& left() const { return left_; }
    const Hand& right() const { return right_; }
    bool inputActive() const { return inputActive_; }

private:
    bool createActions();
    bool createSpaces();
    void destroySpaces();

    XrInstance instance_ = XR_NULL_HANDLE;
    XrSession session_ = XR_NULL_HANDLE;
    XrSpace referenceSpace_ = XR_NULL_HANDLE;

    XrActionSet actionSet_ = XR_NULL_HANDLE;
    XrAction leftAimAction_ = XR_NULL_HANDLE;
    XrAction rightAimAction_ = XR_NULL_HANDLE;
    XrAction leftTriggerAction_ = XR_NULL_HANDLE;
    XrAction rightTriggerAction_ = XR_NULL_HANDLE;

    XrPath leftHandPath_ = XR_NULL_PATH;
    XrPath rightHandPath_ = XR_NULL_PATH;

    XrSpace leftSpace_ = XR_NULL_HANDLE;
    XrSpace rightSpace_ = XR_NULL_HANDLE;

    XrPosef headPose_{};
    Hand left_{};
    Hand right_{};
    bool inputActive_ = false;
};
