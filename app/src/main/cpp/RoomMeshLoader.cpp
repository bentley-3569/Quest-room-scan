#include "RoomMeshLoader.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

#include "Log.h"
#include "Math3D.h"

namespace {

// ---- Fallback scene tuning -------------------------------------------------
constexpr float kGridHalfExtent = 6.0f;   // metres from the centre
constexpr float kGridSpacing = 0.5f;      // metres between grid lines

// Upper bound for one mesh read on the main thread. A room mesh is copied with
// many blocking calls; this keeps one frame from stalling for long. If the
// budget runs out the triangles read so far are kept, so the room still shows.
constexpr auto kMeshReadBudget = std::chrono::milliseconds(250);

// ---- Neon palette ----------------------------------------------------------
void ColourForSemanticLabel(XrSemanticLabelMETA label, float colour[3]) {
    switch (label) {
        case XR_SEMANTIC_LABEL_FLOOR_META:
            colour[0] = 0.10f; colour[1] = 0.95f; colour[2] = 1.00f;  // cyan
            break;
        case XR_SEMANTIC_LABEL_CEILING_META:
            colour[0] = 0.55f; colour[1] = 0.30f; colour[2] = 1.00f;  // violet
            break;
        case XR_SEMANTIC_LABEL_WALL_FACE_META:
            colour[0] = 1.00f; colour[1] = 0.20f; colour[2] = 0.75f;  // magenta
            break;
        case XR_SEMANTIC_LABEL_INNER_WALL_FACE_META:
            colour[0] = 0.95f; colour[1] = 0.40f; colour[2] = 0.95f;
            break;
        case XR_SEMANTIC_LABEL_INVISIBLE_WALL_FACE_META:
            colour[0] = 0.30f; colour[1] = 0.55f; colour[2] = 1.00f;
            break;
        case XR_SEMANTIC_LABEL_DOOR_FRAME_META:
            colour[0] = 1.00f; colour[1] = 0.85f; colour[2] = 0.15f;  // amber
            break;
        case XR_SEMANTIC_LABEL_WINDOW_FRAME_META:
            colour[0] = 0.20f; colour[1] = 1.00f; colour[2] = 0.55f;  // green
            break;
        default:
            colour[0] = 0.80f; colour[1] = 0.80f; colour[2] = 0.85f;
            break;
    }
}

// "0123456789abcdef..." for the first bytes of a uuid, used only in log lines.
void UuidToShortString(const XrUuidEXT& uuid, char out[9]) {
    static const char* hex = "0123456789abcdef";
    for (int i = 0; i < 4; ++i) {
        out[i * 2 + 0] = hex[(uuid.data[i] >> 4) & 0xF];
        out[i * 2 + 1] = hex[uuid.data[i] & 0xF];
    }
    out[8] = '\0';
}

}  // namespace

// ---------------------------------------------------------------------------
// RoomMeshData
// ---------------------------------------------------------------------------

void RoomMeshData::clear() {
    vertices.clear();
    triangleIndices.clear();
    lineIndices.clear();
}

uint32_t RoomMeshData::addVertex(float x, float y, float z, float r, float g, float b) {
    const uint32_t index = static_cast<uint32_t>(vertices.size() / 6);
    vertices.push_back(x);
    vertices.push_back(y);
    vertices.push_back(z);
    vertices.push_back(r);
    vertices.push_back(g);
    vertices.push_back(b);
    return index;
}

void RoomMeshData::addLine(uint32_t a, uint32_t b) {
    lineIndices.push_back(a);
    lineIndices.push_back(b);
}

void RoomMeshData::addTriangle(uint32_t a, uint32_t b, uint32_t c) {
    triangleIndices.push_back(a);
    triangleIndices.push_back(b);
    triangleIndices.push_back(c);
}

void RoomMeshData::addTriangleWithEdges(uint32_t a, uint32_t b, uint32_t c) {
    addTriangle(a, b, c);
    addLine(a, b);
    addLine(b, c);
    addLine(c, a);
}

RoomMeshData BuildFallbackRoomMesh() {
    RoomMeshData mesh;

    const float gridColour[3] = {0.05f, 0.55f, 0.80f};
    const float axisColour[3] = {0.95f, 0.15f, 0.85f};

    // Glowing floor grid on the reference space origin plane.
    const int lineCount = static_cast<int>(kGridHalfExtent / kGridSpacing);
    for (int i = -lineCount; i <= lineCount; ++i) {
        const float offset = static_cast<float>(i) * kGridSpacing;
        const float* colour = (i == 0) ? axisColour : gridColour;

        const uint32_t a = mesh.addVertex(-kGridHalfExtent, 0.0f, offset,
                                         colour[0], colour[1], colour[2]);
        const uint32_t b = mesh.addVertex(kGridHalfExtent, 0.0f, offset,
                                         colour[0], colour[1], colour[2]);
        mesh.addLine(a, b);

        const uint32_t c = mesh.addVertex(offset, 0.0f, -kGridHalfExtent,
                                         colour[0], colour[1], colour[2]);
        const uint32_t d = mesh.addVertex(offset, 0.0f, kGridHalfExtent,
                                         colour[0], colour[1], colour[2]);
        mesh.addLine(c, d);
    }

    // Floating wireframe cube about 2.5 m in front of the default view direction.
    const float cubeColour[3] = {0.25f, 1.00f, 0.90f};
    const float centre[3] = {0.0f, 1.30f, -2.50f};
    const float half = 0.35f;

    uint32_t corner[8];
    for (int i = 0; i < 8; ++i) {
        const float x = centre[0] + ((i & 1) ? half : -half);
        const float y = centre[1] + ((i & 2) ? half : -half);
        const float z = centre[2] + ((i & 4) ? half : -half);
        corner[i] = mesh.addVertex(x, y, z, cubeColour[0], cubeColour[1], cubeColour[2]);
    }

    static const int kEdges[12][2] = {
        {0, 1}, {0, 2}, {0, 4}, {1, 3}, {1, 5}, {2, 3},
        {2, 6}, {3, 7}, {4, 5}, {4, 6}, {5, 7}, {6, 7},
    };
    for (const auto& edge : kEdges) {
        mesh.addLine(corner[edge[0]], corner[edge[1]]);
    }

    return mesh;
}

// ---------------------------------------------------------------------------
// RoomMeshLoader
// ---------------------------------------------------------------------------

RoomMeshLoader::~RoomMeshLoader() {
    shutdown();
}

bool RoomMeshLoader::initialize(XrInstance instance, XrSession session, bool roomMeshSupported,
                                bool triangleMeshSupported, bool querySupported) {
    instance_ = instance;
    session_ = session;

    if (instance_ == XR_NULL_HANDLE || session_ == XR_NULL_HANDLE) {
        status_ = "room mesh unavailable (no OpenXR session)";
        return false;
    }

    auto load = [this](const char* name, PFN_xrVoidFunction* function) {
        *function = nullptr;
        const XrResult result = xrGetInstanceProcAddr(instance_, name, function);
        if (XR_FAILED(result) || *function == nullptr) {
            LOGW("OpenXR function %s is not available (%d)", name, (int)result);
            return false;
        }
        return true;
    };

    const bool hasQuery = querySupported &&
                          load("xrQuerySpacesFB", reinterpret_cast<PFN_xrVoidFunction*>(&querySpaces_)) &&
                          load("xrRetrieveSpaceQueryResultsFB",
                               reinterpret_cast<PFN_xrVoidFunction*>(&retrieveSpaceQueryResults_));

    const bool hasComponents =
        load("xrGetSpaceComponentStatusFB",
             reinterpret_cast<PFN_xrVoidFunction*>(&getSpaceComponentStatus_));
    load("xrSetSpaceComponentStatusFB",
         reinterpret_cast<PFN_xrVoidFunction*>(&setSpaceComponentStatus_));

    bool hasRoomMesh = false;
    if (roomMeshSupported) {
        hasRoomMesh =
            load("xrGetSpaceRoomMeshMETA", reinterpret_cast<PFN_xrVoidFunction*>(&getSpaceRoomMesh_)) &&
            load("xrGetSpaceRoomMeshFaceIndicesMETA",
                 reinterpret_cast<PFN_xrVoidFunction*>(&getSpaceRoomMeshFaceIndices_));
    }

    const bool hasTriangleMesh =
        triangleMeshSupported &&
        load("xrGetSpaceTriangleMeshMETA", reinterpret_cast<PFN_xrVoidFunction*>(&getSpaceTriangleMesh_));

    // XR_FB_scene: only used to log the room layout (floor / ceiling / walls).
    load("xrGetSpaceRoomLayoutFB", reinterpret_cast<PFN_xrVoidFunction*>(&getSpaceRoomLayout_));

    if (!hasQuery || !hasComponents || (!hasRoomMesh && !hasTriangleMesh)) {
        status_ = "scene extensions not supported (fallback scene)";
        LOGW("Room mesh extensions unavailable; using the fallback scene.");
        return false;
    }

    status_ = "searching for a room scan...";
    LOGI("Room mesh loader ready (room mesh: %s, triangle mesh: %s)",
         hasRoomMesh ? "yes" : "no", hasTriangleMesh ? "yes" : "no");
    return true;
}

void RoomMeshLoader::shutdown() {
    for (XrSpace space : pendingSpaces_) {
        if (space != XR_NULL_HANDLE) {
            xrDestroySpace(space);
        }
    }
    pendingSpaces_.clear();

    querySpaces_ = nullptr;
    retrieveSpaceQueryResults_ = nullptr;
    getSpaceComponentStatus_ = nullptr;
    setSpaceComponentStatus_ = nullptr;
    getSpaceRoomMesh_ = nullptr;
    getSpaceRoomMeshFaceIndices_ = nullptr;
    getSpaceTriangleMesh_ = nullptr;
    getSpaceRoomLayout_ = nullptr;

    instance_ = XR_NULL_HANDLE;
    session_ = XR_NULL_HANDLE;
}

void RoomMeshLoader::prepareRetry() {
    if (!permissionDenied_) {
        return;
    }
    permissionDenied_ = false;
    queryStarted_ = false;
    status_ = "retrying the room query after the permission dialog";
}

void RoomMeshLoader::requestRoomMesh(XrSpace referenceSpace, XrTime displayTime) {
    if (queryStarted_ || querySpaces_ == nullptr || session_ == XR_NULL_HANDLE) {
        return;
    }
    // Already asked, or the headset refused once (for example because the
    // spatial data permission is missing). Never retry in a loop: the fallback
    // scene keeps rendering instead.
    if (queryStarted_) {
        return;
    }
    queryStarted_ = true;

    // Ask the runtime for the room entity. The room mesh component carries the
    // walls, floor, ceiling and furniture of the scanned room.
    const XrSpaceComponentTypeFB componentType = (getSpaceRoomMesh_ != nullptr)
                                                    ? XR_SPACE_COMPONENT_TYPE_ROOM_MESH_META
                                                    : XR_SPACE_COMPONENT_TYPE_TRIANGLE_MESH_META;

    XrSpaceStorageLocationFilterInfoFB storageFilter{
        XR_TYPE_SPACE_STORAGE_LOCATION_FILTER_INFO_FB};
    storageFilter.location = XR_SPACE_STORAGE_LOCATION_LOCAL_FB;

    XrSpaceComponentFilterInfoFB componentFilter{XR_TYPE_SPACE_COMPONENT_FILTER_INFO_FB};
    componentFilter.next = &storageFilter;
    componentFilter.componentType = componentType;

    XrSpaceQueryInfoFB queryInfo{XR_TYPE_SPACE_QUERY_INFO_FB};
    queryInfo.queryAction = XR_SPACE_QUERY_ACTION_LOAD_FB;
    queryInfo.maxResultCount = 8;
    queryInfo.timeout = 0;
    queryInfo.filter = reinterpret_cast<const XrSpaceFilterInfoBaseHeaderFB*>(&componentFilter);

    XrAsyncRequestIdFB requestId = 0;
    const XrResult result = querySpaces_(
        session_, reinterpret_cast<const XrSpaceQueryInfoBaseHeaderFB*>(&queryInfo), &requestId);
    if (XR_FAILED(result)) {
        // queryStarted_ stays true on purpose: no retry, no repeated stall.
        if (result == XR_ERROR_PERMISSION_INSUFFICIENT) {
            permissionDenied_ = true;
            status_ = "spatial data permission missing (fallback scene)";
            LOGW("Spatial data permission missing. Accept the dialog on the headset, or run: "
                 "adb shell pm grant com.example.neonroom com.oculus.permission.USE_SCENE");
        } else {
            status_ = "room query failed (fallback scene)";
        }
        LOGE("xrQuerySpacesFB failed: %d", (int)result);
        return;
    }

    LOGI("Room query started for component type %d", (int)componentType);
}

bool RoomMeshLoader::handleEvent(const XrEventDataBuffer& event, XrSpace referenceSpace,
                                 XrTime displayTime) {
    switch (event.type) {
        case XR_TYPE_EVENT_DATA_SPACE_QUERY_RESULTS_AVAILABLE_FB: {
            if (retrieveSpaceQueryResults_ == nullptr) {
                return false;
            }
            const auto* available =
                reinterpret_cast<const XrEventDataSpaceQueryResultsAvailableFB*>(&event);

            XrSpaceQueryResultsFB results{XR_TYPE_SPACE_QUERY_RESULTS_FB};
            XrResult result = retrieveSpaceQueryResults_(session_, available->requestId, &results);
            if (XR_FAILED(result) || results.resultCountOutput == 0) {
                LOGW("Room query returned no results (%d)", (int)result);
                status_ = "no room scan found (fallback scene)";
                return false;
            }

            std::vector<XrSpaceQueryResultFB> list(results.resultCountOutput);
            results.resultCapacityInput = static_cast<uint32_t>(list.size());
            results.results = list.data();
            result = retrieveSpaceQueryResults_(session_, available->requestId, &results);
            if (XR_FAILED(result)) {
                LOGE("xrRetrieveSpaceQueryResultsFB failed: %d", (int)result);
                return false;
            }

            bool changed = false;
            for (uint32_t i = 0; i < results.resultCountOutput; ++i) {
                XrSpace space = list[i].space;
                if (space == XR_NULL_HANDLE) {
                    continue;
                }

                // Prefer the room mesh (semantic faces). If the component is not
                // active yet, switch it on and wait for the completion event.
                bool meshRead = false;
                if (getSpaceRoomMesh_ != nullptr) {
                    XrSpaceComponentStatusFB status{XR_TYPE_SPACE_COMPONENT_STATUS_FB};
                    const bool enabled =
                        getSpaceComponentStatus_ != nullptr &&
                        XR_SUCCEEDED(getSpaceComponentStatus_(
                            space, XR_SPACE_COMPONENT_TYPE_ROOM_MESH_META, &status)) &&
                        status.enabled != XR_FALSE;

                    if (enabled) {
                        meshRead = readRoomMesh(space, referenceSpace, displayTime);
                    } else if (setSpaceComponentStatus_ != nullptr) {
                        XrSpaceComponentStatusSetInfoFB request{
                            XR_TYPE_SPACE_COMPONENT_STATUS_SET_INFO_FB};
                        request.componentType = XR_SPACE_COMPONENT_TYPE_ROOM_MESH_META;
                        request.enabled = XR_TRUE;
                        request.timeout = 0;
                        XrAsyncRequestIdFB requestId = 0;
                        if (XR_SUCCEEDED(
                                setSpaceComponentStatus_(space, &request, &requestId))) {
                            pendingSpaces_.push_back(space);
                            status_ = "enabling the room mesh...";
                            continue;  // keep this space alive until it completes
                        }
                    }
                }

                if (!meshRead && !hasRoomMesh_ && getSpaceTriangleMesh_ != nullptr) {
                    meshRead = readTriangleMesh(space, referenceSpace, displayTime);
                }

                if (meshRead) {
                    hasRoomMesh_ = true;
                    changed = true;
                    status_ = "room mesh loaded";
                }
                xrDestroySpace(space);
            }
            return changed;
        }

        case XR_TYPE_EVENT_DATA_SPACE_SET_STATUS_COMPLETE_FB: {
            const auto* complete =
                reinterpret_cast<const XrEventDataSpaceSetStatusCompleteFB*>(&event);
            if (XR_FAILED(complete->result) || complete->space == XR_NULL_HANDLE) {
                LOGW("Enabling a spatial component failed: %d", (int)complete->result);
                return false;
            }

            bool changed = false;
            if (complete->componentType == XR_SPACE_COMPONENT_TYPE_ROOM_MESH_META) {
                changed = readRoomMesh(complete->space, referenceSpace, displayTime);
            } else if (complete->componentType == XR_SPACE_COMPONENT_TYPE_TRIANGLE_MESH_META) {
                changed = readTriangleMesh(complete->space, referenceSpace, displayTime);
            } else {
                break;
            }

            if (changed) {
                hasRoomMesh_ = true;
                status_ = "room mesh loaded";
            }

            for (auto it = pendingSpaces_.begin(); it != pendingSpaces_.end(); ++it) {
                if (*it == complete->space) {
                    xrDestroySpace(*it);
                    pendingSpaces_.erase(it);
                    break;
                }
            }
            return changed;
        }

        default:
            break;
    }
    return false;
}

bool RoomMeshLoader::readRoomMesh(XrSpace roomSpace, XrSpace referenceSpace,
                                  XrTime displayTime) {
    if (getSpaceRoomMesh_ == nullptr || getSpaceRoomMeshFaceIndices_ == nullptr) {
        return false;
    }

    // Ask for the semantic labels that matter for the neon look. Faces with a
    // label that is not in this list are still returned, with an "unknown" label.
    static const XrSemanticLabelMETA kLabels[] = {
        XR_SEMANTIC_LABEL_FLOOR_META,           XR_SEMANTIC_LABEL_CEILING_META,
        XR_SEMANTIC_LABEL_WALL_FACE_META,       XR_SEMANTIC_LABEL_INNER_WALL_FACE_META,
        XR_SEMANTIC_LABEL_INVISIBLE_WALL_FACE_META, XR_SEMANTIC_LABEL_DOOR_FRAME_META,
        XR_SEMANTIC_LABEL_WINDOW_FRAME_META,
    };

    XrSpaceRoomMeshGetInfoMETA getInfo{XR_TYPE_SPACE_ROOM_MESH_GET_INFO_META};
    getInfo.recognizedSemanticLabelCount = sizeof(kLabels) / sizeof(kLabels[0]);
    getInfo.recognizedSemanticLabels = kLabels;

    // First call: sizes only.
    XrRoomMeshMETA roomMesh{XR_TYPE_ROOM_MESH_META};
    XrResult result = getSpaceRoomMesh_(roomSpace, &getInfo, &roomMesh);
    if (XR_FAILED(result) || roomMesh.vertexCountOutput == 0 || roomMesh.faceCountOutput == 0) {
        LOGW("xrGetSpaceRoomMeshMETA returned no data (%d)", (int)result);
        return false;
    }

    std::vector<XrVector3f> vertices(roomMesh.vertexCountOutput);
    std::vector<XrRoomMeshFaceMETA> faces(roomMesh.faceCountOutput);
    roomMesh.vertexCapacityInput = static_cast<uint32_t>(vertices.size());
    roomMesh.vertices = vertices.data();
    roomMesh.faceCapacityInput = static_cast<uint32_t>(faces.size());
    roomMesh.faces = faces.data();

    result = getSpaceRoomMesh_(roomSpace, &getInfo, &roomMesh);
    if (XR_FAILED(result)) {
        LOGE("xrGetSpaceRoomMeshMETA (data) failed: %d", (int)result);
        return false;
    }

    // Room mesh vertices live in room space. Bake the room -> reference space
    // transform into the vertices so the renderer only needs view/projection.
    XrPosef roomPose = XrPoseIdentity();
    if (!locateInReferenceSpace(roomSpace, referenceSpace, displayTime, roomPose)) {
        LOGW("Could not locate the room space; using the identity pose.");
    }

    RoomMeshData data;
    data.vertices.reserve(static_cast<size_t>(roomMesh.vertexCountOutput) * 6);
    uint32_t triangleCount = 0;
    const auto readStart = std::chrono::steady_clock::now();

    for (uint32_t faceIndex = 0; faceIndex < roomMesh.faceCountOutput; ++faceIndex) {
        // Stay inside the time budget so one event cannot stall the frame loop.
        if ((faceIndex & 0x1FU) == 0x1FU &&
            std::chrono::steady_clock::now() - readStart > kMeshReadBudget) {
            LOGW("Room mesh read stopped after %u of %u faces (time budget)", faceIndex,
                 roomMesh.faceCountOutput);
            break;
        }

        XrRoomMeshFaceIndicesMETA faceIndices{XR_TYPE_ROOM_MESH_FACE_INDICES_META};
        result = getSpaceRoomMeshFaceIndices_(roomSpace, &faces[faceIndex].uuid, &faceIndices);
        if (XR_FAILED(result) || faceIndices.indexCountOutput == 0) {
            continue;
        }

        std::vector<uint32_t> indices(faceIndices.indexCountOutput);
        faceIndices.indexCapacityInput = static_cast<uint32_t>(indices.size());
        faceIndices.indices = indices.data();
        result = getSpaceRoomMeshFaceIndices_(roomSpace, &faces[faceIndex].uuid, &faceIndices);
        if (XR_FAILED(result)) {
            continue;
        }

        float colour[3];
        ColourForSemanticLabel(faces[faceIndex].semanticLabel, colour);

        for (size_t i = 0; i + 2 < indices.size(); i += 3) {
            uint32_t out[3];
            bool valid = true;
            for (int k = 0; k < 3; ++k) {
                const uint32_t source = indices[i + k];
                if (source >= vertices.size()) {
                    valid = false;
                    break;
                }
                const float local[3] = {vertices[source].x, vertices[source].y,
                                        vertices[source].z};
                float world[3];
                TransformPoint(roomPose, local, world);
                out[k] = data.addVertex(world[0], world[1], world[2], colour[0], colour[1],
                                        colour[2]);
            }
            if (!valid) {
                continue;
            }
            data.addTriangleWithEdges(out[0], out[1], out[2]);
            ++triangleCount;
        }
    }

    if (triangleCount == 0) {
        LOGW("Room mesh had no usable triangles.");
        return false;
    }

    mesh_ = std::move(data);
    logRoomLayout(roomSpace);
    LOGI("Room mesh loaded: %u vertices, %u triangles, %u faces", mesh_.vertexCount(),
         triangleCount, roomMesh.faceCountOutput);
    return true;
}

bool RoomMeshLoader::readTriangleMesh(XrSpace space, XrSpace referenceSpace,
                                      XrTime displayTime) {
    if (getSpaceTriangleMesh_ == nullptr) {
        return false;
    }

    // Generic fallback from XR_META_spatial_entity_mesh: one colour for the mesh.
    XrSpaceTriangleMeshGetInfoMETA getInfo{XR_TYPE_SPACE_TRIANGLE_MESH_GET_INFO_META};
    XrSpaceTriangleMeshMETA triangleMesh{XR_TYPE_SPACE_TRIANGLE_MESH_META};

    XrResult result = getSpaceTriangleMesh_(space, &getInfo, &triangleMesh);
    if (XR_FAILED(result) || triangleMesh.vertexCountOutput == 0 ||
        triangleMesh.indexCountOutput == 0) {
        return false;
    }

    std::vector<XrVector3f> vertices(triangleMesh.vertexCountOutput);
    std::vector<uint32_t> indices(triangleMesh.indexCountOutput);
    triangleMesh.vertexCapacityInput = static_cast<uint32_t>(vertices.size());
    triangleMesh.vertices = vertices.data();
    triangleMesh.indexCapacityInput = static_cast<uint32_t>(indices.size());
    triangleMesh.indices = indices.data();

    result = getSpaceTriangleMesh_(space, &getInfo, &triangleMesh);
    if (XR_FAILED(result)) {
        return false;
    }

    XrPosef spacePose = XrPoseIdentity();
    locateInReferenceSpace(space, referenceSpace, displayTime, spacePose);

    const float colour[3] = {0.25f, 0.85f, 1.00f};
    RoomMeshData data;
    uint32_t triangleCount = 0;
    const auto readStart = std::chrono::steady_clock::now();
    for (size_t i = 0; i + 2 < indices.size(); i += 3) {
        if ((triangleCount & 0xFFFU) == 0xFFFU &&
            std::chrono::steady_clock::now() - readStart > kMeshReadBudget) {
            LOGW("Triangle mesh read stopped after %u triangles (time budget)", triangleCount);
            break;
        }
        uint32_t out[3];
        bool valid = true;
        for (int k = 0; k < 3; ++k) {
            const uint32_t source = indices[i + k];
            if (source >= vertices.size()) {
                valid = false;
                break;
            }
            const float local[3] = {vertices[source].x, vertices[source].y, vertices[source].z};
            float world[3];
            TransformPoint(spacePose, local, world);
            out[k] = data.addVertex(world[0], world[1], world[2], colour[0], colour[1],
                                    colour[2]);
        }
        if (!valid) {
            continue;
        }
        data.addTriangleWithEdges(out[0], out[1], out[2]);
        ++triangleCount;
    }

    if (triangleCount == 0) {
        return false;
    }

    mesh_ = std::move(data);
    LOGI("Spatial entity triangle mesh loaded: %u triangles", triangleCount);
    return true;
}

void RoomMeshLoader::logRoomLayout(XrSpace roomSpace) {
    if (getSpaceRoomLayout_ == nullptr) {
        return;
    }

    XrRoomLayoutFB layout{XR_TYPE_ROOM_LAYOUT_FB};
    XrResult result = getSpaceRoomLayout_(session_, roomSpace, &layout);
    if (XR_FAILED(result)) {
        LOGW("xrGetSpaceRoomLayoutFB failed: %d", (int)result);
        return;
    }

    const uint32_t wallCount = layout.wallUuidCountOutput;
    std::vector<XrUuidEXT> walls;
    if (wallCount > 0) {
        walls.resize(wallCount);
        layout.wallUuidCapacityInput = wallCount;
        layout.wallUuids = walls.data();
        result = getSpaceRoomLayout_(session_, roomSpace, &layout);
        if (XR_FAILED(result)) {
            LOGW("xrGetSpaceRoomLayoutFB (walls) failed: %d", (int)result);
            return;
        }
    }

    char floorId[9];
    char ceilingId[9];
    UuidToShortString(layout.floorUuid, floorId);
    UuidToShortString(layout.ceilingUuid, ceilingId);
    LOGI("Room layout: floor=%s ceiling=%s walls=%u", floorId, ceilingId,
         layout.wallUuidCountOutput);
}

bool RoomMeshLoader::locateInReferenceSpace(XrSpace space, XrSpace referenceSpace,
                                           XrTime displayTime, XrPosef& outPose) const {
    XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};
    const XrResult result = xrLocateSpace(space, referenceSpace, displayTime, &location);
    if (XR_FAILED(result)) {
        return false;
    }
    if ((location.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) == 0 ||
        (location.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT) == 0) {
        return false;
    }
    outPose = location.pose;
    return true;
}
