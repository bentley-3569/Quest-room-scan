#pragma once

// Small self contained 3D math used by the renderer.
// Matrices are column-major, which is the layout OpenGL ES expects when the
// data is uploaded with glUniformMatrix4fv(..., GL_FALSE, data).

#include <cmath>
#include <openxr/openxr.h>

struct Mat4 {
    float m[16];
};

inline Mat4 Mat4Identity() {
    Mat4 out{};
    out.m[0] = out.m[5] = out.m[10] = out.m[15] = 1.0f;
    return out;
}

// Returns a * b (apply b first, then a).
inline Mat4 Mat4Multiply(const Mat4& a, const Mat4& b) {
    Mat4 out{};
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a.m[k * 4 + row] * b.m[column * 4 + k];
            }
            out.m[column * 4 + row] = sum;
        }
    }
    return out;
}

// Off-centre asymmetric projection built from the per-eye OpenXR field of view.
inline Mat4 Mat4Perspective(const XrFovf& fov, float nearZ, float farZ) {
    const float tanLeft = std::tan(fov.angleLeft);
    const float tanRight = std::tan(fov.angleRight);
    const float tanUp = std::tan(fov.angleUp);
    const float tanDown = std::tan(fov.angleDown);

    const float width = tanRight - tanLeft;
    const float height = tanDown - tanUp;

    Mat4 out{};
    out.m[0] = 2.0f / width;
    out.m[5] = 2.0f / height;
    out.m[8] = (tanRight + tanLeft) / width;
    out.m[9] = (tanUp + tanDown) / height;
    out.m[10] = -(farZ + nearZ) / (farZ - nearZ);
    out.m[11] = -1.0f;
    out.m[14] = -(2.0f * farZ * nearZ) / (farZ - nearZ);
    return out;
}

// Inverse of a rigid pose (rotation + translation), used as a view matrix.
inline Mat4 Mat4ViewFromPose(const XrPosef& pose) {
    const float x = pose.orientation.x;
    const float y = pose.orientation.y;
    const float z = pose.orientation.z;
    const float w = pose.orientation.w;

    const float r00 = 1.0f - 2.0f * (y * y + z * z);
    const float r01 = 2.0f * (x * y - z * w);
    const float r02 = 2.0f * (x * z + y * w);
    const float r10 = 2.0f * (x * y + z * w);
    const float r11 = 1.0f - 2.0f * (x * x + z * z);
    const float r12 = 2.0f * (y * z - x * w);
    const float r20 = 2.0f * (x * z - y * w);
    const float r21 = 2.0f * (y * z + x * w);
    const float r22 = 1.0f - 2.0f * (x * x + y * y);

    const float tx = pose.position.x;
    const float ty = pose.position.y;
    const float tz = pose.position.z;

    Mat4 out{};
    out.m[0] = r00;
    out.m[1] = r01;
    out.m[2] = r02;
    out.m[4] = r10;
    out.m[5] = r11;
    out.m[6] = r12;
    out.m[8] = r20;
    out.m[9] = r21;
    out.m[10] = r22;
    out.m[12] = -(r00 * tx + r10 * ty + r20 * tz);
    out.m[13] = -(r01 * tx + r11 * ty + r21 * tz);
    out.m[14] = -(r02 * tx + r12 * ty + r22 * tz);
    out.m[15] = 1.0f;
    return out;
}

// Rotates a vector by a unit quaternion and adds a translation.
inline void TransformPoint(const XrPosef& pose, const float in[3], float out[3]) {
    const float qx = pose.orientation.x;
    const float qy = pose.orientation.y;
    const float qz = pose.orientation.z;
    const float qw = pose.orientation.w;

    // t = 2 * cross(q.xyz, v)
    const float tx = 2.0f * (qy * in[2] - qz * in[1]);
    const float ty = 2.0f * (qz * in[0] - qx * in[2]);
    const float tz = 2.0f * (qx * in[1] - qy * in[0]);

    // v' = v + q.w * t + cross(q.xyz, t)
    out[0] = in[0] + qw * tx + (qy * tz - qz * ty) + pose.position.x;
    out[1] = in[1] + qw * ty + (qz * tx - qx * tz) + pose.position.y;
    out[2] = in[2] + qw * tz + (qx * ty - qy * tx) + pose.position.z;
}

inline XrPosef XrPoseIdentity() {
    XrPosef pose{};
    pose.orientation.w = 1.0f;
    return pose;
}
