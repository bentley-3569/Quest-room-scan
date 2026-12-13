#pragma once

// Loads the spatial room mesh that the headset scanned with its Scene model.
//
// Extensions used:
//   XR_FB_spatial_entity          - spatial entities (XrSpace based data)
//   XR_FB_spatial_entity_query    - xrQuerySpacesFB to find the room entity
//   XR_FB_scene                   - room layout component (floor / ceiling / walls)
//   XR_META_spatial_entity_mesh   - xrGetSpaceTriangleMeshMETA (generic mesh)
//   XR_META_spatial_entity_room_mesh - xrGetSpaceRoomMeshMETA (mesh with
//                                     per face semantic labels)
//
// The loader only produces CPU data (RoomMeshData). Turning that data into GPU
// buffers is the job of Renderer, and the fallback scene is built here as well
// so the rest of the app does not care where the geometry came from.

#include <cstdint>
#include <vector>

#include <openxr/openxr.h>

// Interleaved vertices: position (x, y, z) then colour (r, g, b).
// Two index lists let the renderer draw filled triangles and neon edges from
// the same vertex buffer.
struct RoomMeshData {
    std::vector<float> vertices;
    std::vector<uint32_t> triangleIndices;
    std::vector<uint32_t> lineIndices;

    void clear();
    bool empty() const { return triangleIndices.empty() && lineIndices.empty(); }
    uint32_t vertexCount() const { return static_cast<uint32_t>(vertices.size() / 6); }

    uint32_t addVertex(float x, float y, float z, float r, float g, float b);
    void addLine(uint32_t a, uint32_t b);
    void addTriangle(uint32_t a, uint32_t b, uint32_t c);
    void addTriangleWithEdges(uint32_t a, uint32_t b, uint32_t c);
};

// Glowing grid floor plus a floating wireframe cube. Used when the headset has
// no room scan yet, so the app can still be verified.
RoomMeshData BuildFallbackRoomMesh();

class RoomMeshLoader {
public:
    RoomMeshLoader() = default;
    ~RoomMeshLoader();

    RoomMeshLoader(const RoomMeshLoader&) = delete;
    RoomMeshLoader& operator=(const RoomMeshLoader&) = delete;

    // Resolves the extension entry points. Safe to call when the extensions are
    // missing: the loader then reports "unavailable" and keeps the fallback.
    bool initialize(XrInstance instance, XrSession session,
                    bool roomMeshSupported, bool triangleMeshSupported, bool querySupported);

    void shutdown();

    // Starts a one shot query for room mesh entities. Call once the session runs.
    void requestRoomMesh(XrSpace referenceSpace, XrTime displayTime);

    // Handles scene related OpenXR events. Returns true if the mesh changed.
    bool handleEvent(const XrEventDataBuffer& event, XrSpace referenceSpace, XrTime displayTime);

    // True once mesh() holds room geometry from the headset.
    bool hasRoomMesh() const { return hasRoomMesh_; }

    // True when the headset refused the room query because the spatial data
    // permission was not granted yet.
    bool permissionFailed() const { return permissionDenied_; }

    // Allows one more query after the user answered the permission dialog.
    void prepareRetry();

    // Short human readable state, used for logging.
    const char* status() const { return status_; }

    const RoomMeshData& mesh() const { return mesh_; }

private:
    bool readRoomMesh(XrSpace roomSpace, XrSpace referenceSpace, XrTime displayTime);
    bool readTriangleMesh(XrSpace space, XrSpace referenceSpace, XrTime displayTime);
    void logRoomLayout(XrSpace roomSpace);
    bool locateInReferenceSpace(XrSpace space, XrSpace referenceSpace, XrTime displayTime,
                                XrPosef& outPose) const;

    XrInstance instance_ = XR_NULL_HANDLE;
    XrSession session_ = XR_NULL_HANDLE;

    PFN_xrQuerySpacesFB querySpaces_ = nullptr;
    PFN_xrRetrieveSpaceQueryResultsFB retrieveSpaceQueryResults_ = nullptr;
    PFN_xrGetSpaceComponentStatusFB getSpaceComponentStatus_ = nullptr;
    PFN_xrSetSpaceComponentStatusFB setSpaceComponentStatus_ = nullptr;
    PFN_xrGetSpaceRoomMeshMETA getSpaceRoomMesh_ = nullptr;
    PFN_xrGetSpaceRoomMeshFaceIndicesMETA getSpaceRoomMeshFaceIndices_ = nullptr;
    PFN_xrGetSpaceTriangleMeshMETA getSpaceTriangleMesh_ = nullptr;
    PFN_xrGetSpaceRoomLayoutFB getSpaceRoomLayout_ = nullptr;

    RoomMeshData mesh_;
    std::vector<XrSpace> pendingSpaces_;   // spaces waiting for a component to enable
    bool queryStarted_ = false;
    bool hasRoomMesh_ = false;
    bool permissionDenied_ = false;
    const char* status_ = "no room scan found (fallback scene)";
};
