#include "render_internal_3ds.h"

#include <stdio.h>
#include <stdlib.h>

#include "command_parts_3ds.h"
#include "diagnostics_3ds.h"
#include "draw_passes_3ds.h"
#include "paths_3ds.h"
#include "skin_jobs_3ds.h"

using namespace Render3ds;

namespace {

const size_t FAR_RECORD_CAPACITY = 384 * 1024;
const u32 FAR_BUFFER_WORDS = 192 * 1024;
const u32 FAR_WORDS_PER_OBJECT_RESERVE = 64;
const u32 FAR_WORDS_PER_LIGHTS_RESERVE = 160;
const u32 FAR_WORDS_PER_DRAW_RESERVE = 208;
const u32 FAR_WORDS_PER_PROJECTION_RESERVE = 24;
const u32 FAR_WORDS_INIT_RESERVE = 160;
const u32 FAR_WORDS_PER_ATOMIC_FIRST_MESH = 128;
const u32 FAR_WORDS_PER_ATOMIC_EXTRA_MESH = 88;

struct FarObjectRecord {
    float model[3][3];
    float translation[3];
    float posOffset[3];
    float posScale[3];
};

struct FarLightsHeader {
    RwUInt8 present;
    RwUInt8 directionals;
    RwUInt8 locals;
    RwUInt8 pad;
    RwRGBAReal ambient;
};

// Immutable per-mesh material and resolved texture snapshot read on Core 2 during far replay.
struct FarAtomicMeshSnapshot {
    RwUInt32 firstIndex;
    RwUInt32 numIndices;
    GPU_Primitive_t primitive;
    RwRGBA color;
    RwReal surfaceAmbient;
    RwReal surfaceDiffuse;
    ResolvedTexture texture;
    RwUInt8 vertexAlpha;
    RwUInt8 pad[3];
};

// Immutable far-LOD atomic header followed inline by meshCount FarAtomicMeshSnapshot entries.
struct FarAtomicSnapshotHeader {
    PortFarAtomicRecord record;
    const void *vertices;
    const RwUInt16 *indices;
    u32 vertexPhysAddr;
    u32 indicesPhysAddr;
    RwUInt32 numVertices;
    int vertexLayout;
    PortWorldPackTransform pack;
    RwUInt16 meshCount;
    RwUInt8 normals;
    RwUInt8 pad;
};

void DeferFarList();
void RestoreFarBreakState(bool hadObject);
void FlushDirtyFarProjection();

u32 FarRecordWordReserve(FarRecordTag tag)
{
    if (tag == FAR_RECORD_OBJECT)
        return FAR_WORDS_PER_OBJECT_RESERVE;
    if (tag == FAR_RECORD_LIGHTS)
        return FAR_WORDS_PER_LIGHTS_RESERVE;
    if (tag == FAR_RECORD_DRAW)
        return FAR_WORDS_PER_DRAW_RESERVE;
    if (tag == FAR_RECORD_PROJECTION)
        return FAR_WORDS_PER_PROJECTION_RESERVE;
    return 0;
}

void *FarReserveWithBudget(FarRecordTag tag, uint32_t bytes, u32 reserve, u32 draws)
{
    if (!farVerify.recording)
        return NULL;
    if (!farVerify.listMode)
        reserve = 0;
    u32 availWords = (farVerify.farBufferBase < FAR_BUFFER_WORDS &&
                      FAR_BUFFER_WORDS - farVerify.farBufferBase > GX_RESERVED_WORDS)
                         ? (FAR_BUFFER_WORDS - farVerify.farBufferBase - GX_RESERVED_WORDS)
                         : 0u;
    if (reserve && (reserve > availWords || farVerify.wordReserve > availWords - reserve)) {
        FarBreak(FAR_BREAK_FULL);
        return NULL;
    }
    PortFarRecords &records = farVerify.records;
    if (!records.storage || records.used > records.capacity || bytes > records.capacity - records.used) {
        FarBreak(FAR_BREAK_FULL);
        return NULL;
    }
    size_t size = PortFarRecordSize(bytes);
    if (size < bytes || size > records.capacity - records.used) {
        FarBreak(FAR_BREAK_FULL);
        return NULL;
    }
    uint8_t *out = records.storage + records.used;
    uint32_t rawTag = (uint32_t)tag;
    memcpy(out, &rawTag, sizeof(rawTag));
    memcpy(out + sizeof(rawTag), &bytes, sizeof(bytes));
    if (size > 2 * sizeof(uint32_t) + bytes)
        memset(out + 2 * sizeof(uint32_t) + bytes, 0, size - 2 * sizeof(uint32_t) - bytes);
    records.used += size;
    farVerify.wordReserve += reserve;
    farVerify.recordCount++;
    farVerify.drawCount += draws;
    return out + 2 * sizeof(uint32_t);
}

void EnsureFarCore2Checked()
{
    if (farVerify.core2Checked)
        return;
    bool new3ds = false;
    bool isNew3ds = R_SUCCEEDED(APT_CheckNew3DS(&new3ds)) && new3ds;
    bool core0Only = PortTestCore0Requested();
    bool skinInline = PortTestSkinInlineRequested();
    farVerify.core2Available = isNew3ds && !core0Only && !skinInline;
    farVerify.core2Checked = true;
}

// Upload any deferred far-pass projection update using direct or citro3d path safely.
void FlushDirtyFarProjection()
{
    if (!farVerify.projectionDirty)
        return;
    if (mainContext.direct.active && !mainContext.writer.open)
        memcpy(C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, projectionUniform, 4), mainContext.view.projection[0].r,
               4 * sizeof(C3D_FVec));
    else
        SetMatrixUniform(mainContext, projectionUniform, &mainContext.view.projection[0], 4);
    mainContext.projectionProgram = PROGRAM_WORLD;
    farVerify.projectionDirty = false;
}

// Re-emit staged object and light uniforms on main context after a mid-pass break
void RestoreFarBreakState(bool hadObject)
{
    if (!mainContext.direct.active || !mainContext.writer.open)
        return;
    FlushDirtyFarProjection();
    if (hadObject) {
        float model[3][3];
        float translation[3];
        float posOffset[3];
        float posScale[3];
        memcpy(model, mainContext.objectModel, sizeof(model));
        memcpy(translation, mainContext.objectTranslation, sizeof(translation));
        memcpy(posOffset, mainContext.objectPosOffset, sizeof(posOffset));
        memcpy(posScale, mainContext.objectPosScale, sizeof(posScale));
        mainContext.objectValid = false;
        SetObjectMatrix(mainContext, model, translation, posOffset, posScale);
    }
    PortWorldLights lightsCopy;
    const PortWorldLights *lightsPtr = NULL;
    if (mainContext.currentLightsValid) {
        CopyActiveLights(lightsCopy, mainContext.currentLights);
        lightsPtr = &lightsCopy;
    }
    mainContext.uniformCache.lightsValid = false;
    SetWorldLights(mainContext, lightsPtr);
}

void ResetFarContext()
{
    farVerify.context = farVerify.start;
    u32 base = farVerify.farBufferBase < FAR_BUFFER_WORDS ? farVerify.farBufferBase : FAR_BUFFER_WORDS;
    farVerify.writerBuffer = farVerify.farBuffer + base;
    farVerify.writerOffset = 0;
    farVerify.writerSize = FAR_BUFFER_WORDS - base;
    farVerify.context.writer.buffer = &farVerify.writerBuffer;
    farVerify.context.writer.offset = &farVerify.writerOffset;
    farVerify.context.writer.size = &farVerify.writerSize;
    farVerify.context.writer.reserve = GX_RESERVED_WORDS;
    // Replay context writes directly into its dedicated linear farBuffer without citro3d
    PortGpuOpen(farVerify.context.writer);
    memcpy(farVerify.floats, farVerify.startFloats, sizeof(farVerify.floats));
    memcpy(farVerify.ints, farVerify.startInts, sizeof(farVerify.ints));
    farVerify.bools = farVerify.startBools;
    farVerify.context.floatUniforms = farVerify.floats;
    farVerify.context.intUniforms = farVerify.ints;
    farVerify.context.boolUniforms = &farVerify.bools;
    farVerify.context.main = false;
}

// Expand one snapshotted far-LOD atomic into direct GPU draw commands on Core 2.
void ReplayFarAtomic(RenderContext &c, const FarAtomicSnapshotHeader &header, const FarAtomicMeshSnapshot *snapshots,
                     u32 stopWord, bool *stopped)
{
    const PortFarAtomicRecord &record = header.record;
    if (!header.vertices || !header.indices)
        return;
    float translation[3] = {
        -c.view.origin.x + record.position[0],
        -c.view.origin.y + record.position[1],
        -c.view.origin.z + record.position[2],
    };
    SetObjectMatrix(c, record.model, translation, header.pack.posOffset, header.pack.posScale);
    if (c.direct.lost)
        return;
    if (PortGpuWords(c.writer) > stopWord) {
        *stopped = true;
        return;
    }
    SetDayNight(c, record.dayNightBalance);
    RwCullMode savedCull = c.state.cullMode;
    c.state.cullMode = (RwCullMode)record.cullMode;

    const bool lit = (record.flags & PORT_FAR_ATOMIC_LIT) != 0;

    PortWorldMesh mesh;
    mesh.drawClass = (PortDrawClass)record.drawClass;
    mesh.vertices = header.vertices;
    mesh.vertexPhysAddr = header.vertexPhysAddr;
    mesh.vertexLayout = header.vertexLayout;
    if (header.pack.packed) {
        mesh.uvScale[0] = header.pack.uvScale[0];
        mesh.uvScale[1] = header.pack.uvScale[1];
        mesh.uvOffset[0] = header.pack.uvOffset[0];
        mesh.uvOffset[1] = header.pack.uvOffset[1];
    } else {
        mesh.uvScale[0] = 0.0f;
        mesh.uvScale[1] = 0.0f;
        mesh.uvOffset[0] = 0.0f;
        mesh.uvOffset[1] = 0.0f;
    }
    mesh.texture = NULL;
    mesh.stateTexture = false;
    mesh.lit = lit;
    mesh.directionals = header.normals != 0;
    mesh.rows = false;
    mesh.grassBend = false;
    mesh.bend = 0.0f;
    mesh.lastingIndices = true;
    mesh.lastingVertices = true;
    mesh.skinned = false;
    mesh.infinityDepth = false;

    bool counted = false;
    for (RwUInt16 i = 0; i < header.meshCount; i++) {
        const FarAtomicMeshSnapshot &snap = snapshots[i];
        mesh.indices = header.indices + snap.firstIndex;
        mesh.indexPhysAddr = header.indicesPhysAddr ? header.indicesPhysAddr + snap.firstIndex * sizeof(RwUInt16) : 0;
        mesh.numVertices = counted ? 0 : header.numVertices;
        mesh.numIndices = snap.numIndices;
        mesh.primitive = snap.primitive;
        mesh.color = snap.color;
        mesh.surfaceAmbient = snap.surfaceAmbient;
        mesh.surfaceDiffuse = snap.surfaceDiffuse;
        mesh.vertexAlpha = snap.vertexAlpha != 0;
        ResolvedDraw resolved;
        ResolveDrawWithTexture(c, mesh, snap.texture, false, resolved);
        if (!resolved.plain)
            continue;
        if (WriteDraw(c, mesh, resolved))
            counted = true;
        if (c.direct.lost)
            break;
        if (PortGpuWords(c.writer) > stopWord) {
            *stopped = true;
            break;
        }
    }
    c.state.cullMode = savedCull;
    SetDayNight(c, -1.0f);
}

void ReplayFarRecords(RenderContext &c, const PortFarRecords &records, u32 stopWord, int *stopRecord)
{
    size_t cursor = 0;
    uint32_t tag, bytes;
    const void *data;
    int index = 0;
    *stopRecord = -1;
    while (PortFarRecordsRead(records, &cursor, &tag, &data, &bytes)) {
        if (tag == FAR_RECORD_OBJECT && bytes == sizeof(FarObjectRecord)) {
            const FarObjectRecord *object = (const FarObjectRecord *)data;
            SetObjectMatrix(c, object->model, object->translation, object->posOffset, object->posScale);
        } else if (tag == FAR_RECORD_LIGHTS && bytes >= 4) {
            const uint8_t *p = (const uint8_t *)data;
            if (!p[0]) {
                SetWorldLights(c, NULL);
            } else if (bytes >= sizeof(FarLightsHeader)) {
                FarLightsHeader hdr;
                memcpy(&hdr, p, sizeof(hdr));
                int dirCount = hdr.directionals <= PORT_MAX_DIRECTIONALS ? hdr.directionals : PORT_MAX_DIRECTIONALS;
                int locCount = hdr.locals <= PORT_MAX_LOCALS ? hdr.locals : PORT_MAX_LOCALS;
                size_t expected = sizeof(FarLightsHeader) +
                                  (size_t)dirCount * (sizeof(RwV3d) + sizeof(RwRGBAReal)) +
                                  (size_t)locCount * sizeof(PortLocalLight);
                if (bytes == expected) {
                    PortWorldLights lights;
                    lights.ambient = hdr.ambient;
                    lights.directionals = dirCount;
                    lights.locals = locCount;
                    lights.directionalsDropped = 0;
                    lights.localsDropped = 0;
                    const uint8_t *src = p + sizeof(FarLightsHeader);
                    if (dirCount > 0) {
                        memcpy(lights.direction, src, (size_t)dirCount * sizeof(RwV3d));
                        src += (size_t)dirCount * sizeof(RwV3d);
                        memcpy(lights.color, src, (size_t)dirCount * sizeof(RwRGBAReal));
                        src += (size_t)dirCount * sizeof(RwRGBAReal);
                    }
                    if (locCount > 0)
                        memcpy(lights.local, src, (size_t)locCount * sizeof(PortLocalLight));
                    SetWorldLights(c, &lights);
                }
            }
        } else if (tag == FAR_RECORD_DAY_NIGHT && bytes == sizeof(RwReal)) {
            SetDayNight(c, *(const RwReal *)data);
        } else if (tag == FAR_RECORD_STATE && bytes == sizeof(RenderState)) {
            memcpy(&c.state, data, sizeof(c.state));
            c.stateDirty = STATE_DIRTY_ALL;
        } else if (tag == FAR_RECORD_DRAW && bytes == sizeof(FarDrawRecord)) {
            const FarDrawRecord *record = (const FarDrawRecord *)data;
            WriteDraw(c, record->mesh, record->draw);
        } else if (tag == FAR_RECORD_ATOMIC && bytes >= sizeof(FarAtomicSnapshotHeader)) {
            const FarAtomicSnapshotHeader *header = (const FarAtomicSnapshotHeader *)data;
            size_t needed =
                sizeof(FarAtomicSnapshotHeader) + (size_t)header->meshCount * sizeof(FarAtomicMeshSnapshot);
            if (bytes >= needed) {
                const FarAtomicMeshSnapshot *snapshots =
                    (const FarAtomicMeshSnapshot *)((const uint8_t *)data + sizeof(FarAtomicSnapshotHeader));
                bool stopped = false;
                ReplayFarAtomic(c, *header, snapshots, stopWord, &stopped);
                if (c.direct.lost)
                    return;
                if (stopped) {
                    *stopRecord = index;
                    return;
                }
            }
        } else if (tag == FAR_RECORD_PROJECTION && bytes == sizeof(FarProjectionRecord)) {
            FarProjectionRecord projRec;
            memcpy(&projRec, data, sizeof(projRec));
            c.view.projection[0] = projRec.projection;
            c.view.projection[1] = projRec.projection;
            c.view.fogScale = projRec.fogScale;
            c.view.fogOffset = projRec.fogOffset;
            c.view.perspective = projRec.projection.r[3].x == 0.0f && projRec.projection.r[3].y == 0.0f &&
                                 projRec.projection.r[3].z == 1.0f && projRec.projection.r[3].w == 0.0f;
            c.objectValid = false;
            c.objectModelViewUploaded = false;
            c.objectMvpUploaded = false;
            c.objectNormalsValid = false;
            c.objectCameraNormalsValid = false;
            SetMatrixUniform(c, projectionUniform, &c.view.projection[0], 4);
            c.projectionProgram = PROGRAM_WORLD;
        }
        if (c.direct.lost)
            return;
        if (PortGpuWords(c.writer) > stopWord) {
            *stopRecord = index;
            return;
        }
        index++;
    }
}

// Flush framebuffer caches, pad, and finalize the far command list
void CloseFarList()
{
    Emit(farVerify.context, GPUREG_FRAMEBUFFER_FLUSH, 0xF, 1);
    Emit(farVerify.context, GPUREG_FRAMEBUFFER_INVALIDATE, 0xF, 1);
    Emit(farVerify.context, GPUREG_EARLYDEPTH_CLEAR, 0xF, 1);
    Emit(farVerify.context, GPUREG_FINALIZE, 0xF, 0x12345678);
    if (PortGpuWords(farVerify.context.writer) & 3)
        Emit(farVerify.context, GPUREG_FINALIZE, 0xF, 0x12345678);
    PortGpuCommit(farVerify.context.writer);
}

void QueueFarList()
{
    u32 words = PortGpuWords(farVerify.context.writer);
    if (words == 0)
        return;
    u32 *listBuffer = farVerify.writerBuffer;
    // Advance past this submitted slice on a 32-byte cache line so later passes never overwrite it.
    u32 aligned = (words + 7u) & ~7u;
    if (farVerify.farBufferBase + aligned <= FAR_BUFFER_WORDS)
        farVerify.farBufferBase += aligned;
    else
        farVerify.farBufferBase = FAR_BUFFER_WORDS;
    // Flush farBuffer slice on Core 0 after join to avoid concurrent Core 2 GSP IPC
    GSPGPU_FlushDataCache(listBuffer, words * sizeof(u32));
    gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
    EnsureGxQueueRoom(2);
    GX_ProcessCommandList(listBuffer, words * sizeof(u32), GX_CMDLIST_FLUSH);
    if (stereoOutputActive && stereo3dSlices.active)
        stereoFarBufferUsedThisFrame = true;
    __C3D_Context.flags |= BIT(1);
    gxCmdQueueRun(queue);
    parts.count++;
    farVerify.listStats.words += farVerify.broken ? 0 : words;
}

void AccountFarList()
{
    QueueFarList();
    if (!farVerify.broken) {
        farVerify.listStats.listed++;
        farVerify.listStats.draws += farVerify.drawCount;
        farVerify.listStats.atomics += farVerify.atomicCount;
    }
}

void ReplayFarListOnMain()
{
    ResetFarContext();
    unsigned long long started = PortCountersNow();
    int ignored;
    ReplayFarRecords(farVerify.context, farVerify.records, 0xffffffffu, &ignored);
    farVerify.listStats.replayTicks += PortCountersNow() - started;
    CloseFarList();
    AccountFarList();
    InvalidateFarState(mainContext);
}

void ReplayFarJob(void *)
{
    ResetFarContext();
    unsigned long long started = svcGetSystemTick();
    int ignored;
    ReplayFarRecords(farVerify.context, farVerify.records, 0xffffffffu, &ignored);
    farVerify.jobReplayTicks = svcGetSystemTick() - started;
    CloseFarList();
}

void DeferFarList()
{
    if (!farVerify.listActive)
        return;
    farVerify.listActive = false;
    farVerify.recording = false;
    farVerify.recordingPaused = false;
    if (farVerify.drawCount == 0) {
        if (farVerify.records.used > 0)
            InvalidateFarState(mainContext);
        return;
    }
    SendPart(mainContext, &__C3D_Context.gxQueue);
    if (PortSkinJobsFarStart(ReplayFarJob, NULL)) {
        farVerify.listPending = true;
        InvalidateFarState(mainContext);
        return;
    }
    farVerify.core2Available = false;
    farVerify.listMode = PORT_FAR_LIST_INLINE;
    ReplayFarListOnMain();
}

#ifdef GTASA_3DS_RUN_REPORTS
void ReportFarList()
{
    FarListStats &stats = farVerify.listStats;
    unsigned long long draws = stats.listed ? stats.draws / stats.listed : 0;
    unsigned long long atomics = stats.listed ? stats.atomics / stats.listed : 0;
    unsigned long long words = stats.listed ? stats.words / stats.listed : 0;
    unsigned long long replay = stats.frames ? stats.replayTicks * 1000000ULL / SYSCLOCK_ARM11 / stats.frames : 0;
    unsigned long long wait = stats.frames ? stats.waitTicks * 1000000ULL / SYSCLOCK_ARM11 / stats.frames : 0;
    char detail[256];
    snprintf(detail, sizeof(detail),
             "frames=%u listed=%u draws=%lu atomics=%lu words=%lu breaks=%u (plain=%u program=%u direct=%u im=%u "
             "part=%u full=%u) replay=%luus wait=%luus",
             stats.frames, stats.listed, (unsigned long)draws, (unsigned long)atomics, (unsigned long)words,
             stats.breaks, stats.breaksByReason[FAR_BREAK_PLAIN], stats.breaksByReason[FAR_BREAK_PROGRAM],
             stats.breaksByReason[FAR_BREAK_DIRECT], stats.breaksByReason[FAR_BREAK_IM],
             stats.breaksByReason[FAR_BREAK_PART], stats.breaksByReason[FAR_BREAK_FULL], (unsigned long)replay,
             (unsigned long)wait);
    PortDiagReport("far list", detail);
    memset(&stats, 0, sizeof(stats));
}
#endif

#ifdef GTASA_3DS_TEST_HARNESS
void ReportFarVerify()
{
    FarVerifyStats &stats = farVerify.stats;
    if (farVerify.listMode) {
        char detail[64];
        snprintf(detail, sizeof(detail), "comparison=off farlist=%u", farVerify.listMode);
        PortDiagEvent("far verify", detail);
        memset(&stats, 0, sizeof(stats));
        return;
    }
    unsigned recorded = stats.recorded;
    unsigned long long records = recorded ? stats.records / recorded : 0;
    unsigned long long draws = recorded ? stats.draws / recorded : 0;
    unsigned long long atomics = recorded ? stats.atomics / recorded : 0;
    unsigned long long words = recorded ? stats.words / recorded : 0;
    unsigned long long replay = recorded ? stats.replayTicks * 1000000ULL / SYSCLOCK_ARM11 / recorded : 0;
    unsigned breaks = 0;
    for (int reason = 0; reason < FAR_BREAK_REASONS; reason++)
        breaks += stats.breaks[reason];
    char detail[256];
    snprintf(detail, sizeof(detail),
             "frames=%u recorded=%u records=%lu draws=%lu atomics=%lu words=%lu equal=%u mismatch=%u moved=%u "
             "breaks=%u (plain=%u program=%u direct=%u im=%u part=%u full=%u) replay=%luus",
             stats.frames, stats.recorded, (unsigned long)records, (unsigned long)draws, (unsigned long)atomics,
             (unsigned long)words, stats.equal, stats.mismatch, stats.moved, breaks, stats.breaks[FAR_BREAK_PLAIN],
             stats.breaks[FAR_BREAK_PROGRAM], stats.breaks[FAR_BREAK_DIRECT], stats.breaks[FAR_BREAK_IM],
             stats.breaks[FAR_BREAK_PART], stats.breaks[FAR_BREAK_FULL], (unsigned long)replay);
    PortDiagEvent("far verify", detail);
    memset(&stats, 0, sizeof(stats));
}
#endif

}  // namespace

namespace Render3ds {

FarVerifyState farVerify;

void FarBreak(FarBreakReason reason)
{
    if (!farVerify.recording)
        return;
    bool hadObject = mainContext.objectValid;
    farVerify.recording = false;
    farVerify.recordingPaused = false;
    farVerify.broken = true;
    farVerify.lastRecordedStateValid = false;
    farVerify.recordedLightsSynced = false;
#ifdef GTASA_3DS_TEST_HARNESS
    farVerify.stats.breaks[reason]++;
#endif
    if (farVerify.listMode) {
        farVerify.listStats.breaks++;
        farVerify.listStats.breaksByReason[reason]++;
        if (farVerify.listMode == PORT_FAR_LIST_WORKER &&
            (reason == FAR_BREAK_PLAIN || reason == FAR_BREAK_FULL))
            DeferFarList();
        else
            FlushFarList();
        if (reason != FAR_BREAK_DIRECT && reason != FAR_BREAK_PART)
            RestoreFarBreakState(hadObject);
        FlushDirtyFarProjection();
    } else {
        farVerify.projectionDirty = false;
    }
}

void *FarReserve(FarRecordTag tag, uint32_t bytes)
{
    return FarReserveWithBudget(tag, bytes, FarRecordWordReserve(tag), tag == FAR_RECORD_DRAW ? 1u : 0u);
}

void FarAppendObject(const float model[3][3], const float translation[3], const float posOffset[3],
                     const float posScale[3])
{
    if (!farVerify.recording)
        return;
    FarObjectRecord *record = (FarObjectRecord *)FarReserve(FAR_RECORD_OBJECT, sizeof(FarObjectRecord));
    if (!record)
        return;
    memcpy(record->model, model, sizeof(record->model));
    memcpy(record->translation, translation, sizeof(record->translation));
    memcpy(record->posOffset, posOffset, sizeof(record->posOffset));
    memcpy(record->posScale, posScale, sizeof(record->posScale));
}

void FarAppendLights(const PortWorldLights *lights)
{
    if (!farVerify.recording)
        return;
    if (!lights) {
        uint8_t *slot = (uint8_t *)FarReserve(FAR_RECORD_LIGHTS, 4);
        if (slot)
            memset(slot, 0, 4);
        return;
    }
    int dirCount = lights->directionals < PORT_MAX_DIRECTIONALS ? lights->directionals : PORT_MAX_DIRECTIONALS;
    if (dirCount < 0)
        dirCount = 0;
    int locCount = lights->locals < PORT_MAX_LOCALS ? lights->locals : PORT_MAX_LOCALS;
    if (locCount < 0)
        locCount = 0;
    uint32_t payloadBytes = (uint32_t)(sizeof(FarLightsHeader) +
                                       (size_t)dirCount * (sizeof(RwV3d) + sizeof(RwRGBAReal)) +
                                       (size_t)locCount * sizeof(PortLocalLight));
    uint8_t *slot = (uint8_t *)FarReserve(FAR_RECORD_LIGHTS, payloadBytes);
    if (!slot)
        return;
    FarLightsHeader hdr;
    hdr.present = 1;
    hdr.directionals = (RwUInt8)dirCount;
    hdr.locals = (RwUInt8)locCount;
    hdr.pad = 0;
    hdr.ambient = lights->ambient;
    memcpy(slot, &hdr, sizeof(hdr));
    uint8_t *cursor = slot + sizeof(hdr);
    if (dirCount > 0) {
        memcpy(cursor, lights->direction, (size_t)dirCount * sizeof(RwV3d));
        cursor += (size_t)dirCount * sizeof(RwV3d);
        memcpy(cursor, lights->color, (size_t)dirCount * sizeof(RwRGBAReal));
        cursor += (size_t)dirCount * sizeof(RwRGBAReal);
    }
    if (locCount > 0)
        memcpy(cursor, lights->local, (size_t)locCount * sizeof(PortLocalLight));
}

void StartFarVerify()
{
    PrepareDirectComponents();
    farVerify.records.storage = (uint8_t *)malloc(FAR_RECORD_CAPACITY);
    farVerify.records.capacity = FAR_RECORD_CAPACITY;
    farVerify.farBuffer = (u32 *)linearAlloc(FAR_BUFFER_WORDS * sizeof(u32));
    farVerify.farBufferBase = 0;
    farVerify.farBufferFrameSerial = 0;
    if (!farVerify.records.storage || !farVerify.farBuffer)
        PortDiagFailure("far verify buffers", NULL, 0);
    EnsureFarCore2Checked();
    if (!farVerify.listModeExplicit)
        farVerify.listMode = PortFarDefaultListMode(farVerify.core2Available, false, false);
    else
        farVerify.listMode = PortFarEffectiveListMode(farVerify.listMode, farVerify.core2Available);
}

void StopFarVerify()
{
    CollectFarList();
    farVerify.recording = false;
    farVerify.recordingPaused = false;
    farVerify.listActive = false;
    farVerify.projectionDirty = false;
    free(farVerify.records.storage);
    farVerify.records.storage = NULL;
    farVerify.records.capacity = 0;
    farVerify.records.used = 0;
    if (farVerify.farBuffer) {
        linearFree(farVerify.farBuffer);
        farVerify.farBuffer = NULL;
    }
    farVerify.farBufferBase = 0;
    farVerify.farBufferFrameSerial = 0;
}

void CollectFarList()
{
    if (!farVerify.listPending)
        return;
    unsigned long long waited = 0;
    PortSkinJobsFarJoin(&waited);
    farVerify.listPending = false;
    farVerify.listStats.waitTicks += waited;
    farVerify.listStats.replayTicks += farVerify.jobReplayTicks;
    if (!gspHasGpuRight())
        return;
    AccountFarList();
}

// Replay broken far passes synchronously on main thread to preserve command ordering
void FlushFarList()
{
    if (!farVerify.listActive)
        return;
    farVerify.listActive = false;
    farVerify.recording = false;
    farVerify.recordingPaused = false;
    if (farVerify.drawCount == 0) {
        if (farVerify.records.used > 0)
            InvalidateFarState(mainContext);
        return;
    }
    SendPart(mainContext, &__C3D_Context.gxQueue);
    ReplayFarListOnMain();
}

}  // namespace Render3ds

#ifdef GTASA_3DS_TEST_HARNESS
void PortRenderSetFarVerify(bool enabled)
{
    farVerify.enabled = enabled;
    farVerify.recording = false;
    farVerify.recordingPaused = false;
    farVerify.broken = false;
    farVerify.projectionDirty = false;
    farVerify.totalFrames = 0;
    memset(&farVerify.stats, 0, sizeof(farVerify.stats));
}

void PortRenderSetFarList(int mode)
{
    CollectFarList();
    EnsureFarCore2Checked();
    farVerify.listModeExplicit = true;
    farVerify.listMode = PortFarEffectiveListMode((unsigned)mode, farVerify.core2Available);
    farVerify.recording = false;
    farVerify.recordingPaused = false;
    farVerify.listActive = false;
    farVerify.projectionDirty = false;
    memset(&farVerify.listStats, 0, sizeof(farVerify.listStats));
}
#endif

void PortRenderFarBegin()
{
    CollectFarList();
    if (farVerify.farBufferFrameSerial != frameSerial) {
        farVerify.farBufferBase = 0;
        farVerify.farBufferFrameSerial = frameSerial;
    }
    farVerify.recording = false;
    farVerify.recordingPaused = false;
    farVerify.broken = false;
    farVerify.listActive = false;
    farVerify.projectionDirty = false;
    bool stereoBlocked =
        stereoReplaying || stereo2dSlices.active || mainContext.view.eyes > 1 ||
        (stereoOutputActive && (stereoPhase != STEREO_PHASE_3D || stereo3dReplayedThisFrame ||
                                !stereo3dSlices.active
#ifdef GTASA_3DS_TEST_HARNESS
                                || (farVerify.enabled && !farVerify.listMode)
#endif
                                ));
    if (stereoBlocked)
        return;
#ifdef GTASA_3DS_TEST_HARNESS
    if (farVerify.enabled) {
        farVerify.frame = farVerify.totalFrames++;
        farVerify.stats.frames++;
    }
#endif
    if (farVerify.listMode)
        farVerify.listStats.frames++;
    bool farRoom = farVerify.farBufferBase < FAR_BUFFER_WORDS &&
                   FAR_BUFFER_WORDS - farVerify.farBufferBase > GX_RESERVED_WORDS + FAR_WORDS_INIT_RESERVE;
    PortFarBeginState beginState = {
#ifdef GTASA_3DS_TEST_HARNESS
        farVerify.enabled,
#else
        false,
#endif
        farVerify.listMode,
        farVerify.core2Available,
        stereoBlocked,
        mainContext.direct.frame,
#ifdef GTASA_3DS_TEST_HARNESS
        compare.pending,
#else
        false,
#endif
        PortDrawPassOn(PORT_PASS_FAR),
        DefaultVertexPath(),
        mainContext.view.offscreenTarget != NULL,
        mainContext.view.valid,
        mainContext.view.eyes,
        topBound,
        bottomPassActive,
        farVerify.records.storage != NULL && farVerify.farBuffer != NULL && farRoom,
        true,
    };
    // Ensure two extra GX queue entries remain free for split and replayed list
    if (farVerify.listMode) {
        gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
        beginState.queueReady = queue->numEntries + PartsQueueReserve() + 2 <= queue->maxEntries;
    }
    if (!PortFarShouldRecord(beginState))
        return;
    // Restore world direct mode after batched GPU-skinned peds before snapshotting context state
    FlushColourFilter(mainContext);
    UseProgram(mainContext, PROGRAM_WORLD);
    UnbindPedLightEnv(mainContext);
    EnterDirect(mainContext);
    if (!mainContext.direct.active)
        return;
    if (mainContext.projectionProgram != PROGRAM_WORLD) {
        SetMatrixUniform(mainContext, projectionUniform, &mainContext.view.projection[0], 4);
        mainContext.projectionProgram = PROGRAM_WORLD;
    }
    farVerify.recording = true;
    farVerify.listActive =
        PortFarEffectiveListMode(farVerify.listMode, farVerify.core2Available) != PORT_FAR_LIST_INLINE;
    farVerify.recordCount = 0;
    farVerify.drawCount = 0;
    farVerify.atomicCount = 0;
    farVerify.wordReserve = FAR_WORDS_INIT_RESERVE;
    memcpy(&farVerify.lastRecordedState, &mainContext.state, sizeof(RenderState));
    farVerify.lastRecordedStateValid = true;
    if (!mainContext.lightsLit && mainContext.localCount == 0 && !mainContext.currentLightsValid) {
        farVerify.recordedLightsSynced = true;
    } else if (mainContext.lightsLit && mainContext.currentLightsValid && mainContext.uniformCache.lightsValid) {
        int count = mainContext.currentLights.directionals < PORT_MAX_DIRECTIONALS
                        ? mainContext.currentLights.directionals
                        : PORT_MAX_DIRECTIONALS;
        farVerify.recordedLightsSynced = SameLights(mainContext.currentLights, mainContext.uniformCache.lights, count);
    } else {
        farVerify.recordedLightsSynced = false;
    }
    PortFarRecordsReset(farVerify.records);
    farVerify.start = mainContext;
    memcpy(farVerify.startFloats, mainContext.floatUniforms, sizeof(farVerify.startFloats));
    memcpy(farVerify.startInts, mainContext.intUniforms, sizeof(farVerify.startInts));
    farVerify.startBools = *mainContext.boolUniforms;
#ifdef GTASA_3DS_TEST_HARNESS
    farVerify.mainBuffer = *mainContext.writer.buffer;
    farVerify.mainOffset = PortGpuWords(mainContext.writer);
#endif
}

void PortRenderFarEnd()
{
    farVerify.recordingPaused = false;
    if (farVerify.listMode) {
        bool flushProjection = farVerify.projectionDirty && farVerify.drawCount == 0;
        // Mode 2 offloads intact far-pass command generation to a background worker job
        if (farVerify.listMode == PORT_FAR_LIST_WORKER)
            DeferFarList();
        else
            FlushFarList();
        farVerify.recording = false;
        if (flushProjection)
            FlushDirtyFarProjection();
        else
            farVerify.projectionDirty = false;
#ifdef GTASA_3DS_TEST_HARNESS
    } else if (farVerify.enabled && farVerify.recording && !farVerify.broken) {
        ResetFarContext();
        unsigned long long started = PortCountersNow();
        int ignored;
        ReplayFarRecords(farVerify.context, farVerify.records, 0xffffffffu, &ignored);
        unsigned long long replayTicks = PortCountersNow() - started;
        u32 farWords = PortGpuWords(farVerify.context.writer);
        farVerify.stats.recorded++;
        farVerify.stats.records += farVerify.recordCount;
        farVerify.stats.draws += farVerify.drawCount;
        farVerify.stats.atomics += farVerify.atomicCount;
        farVerify.stats.words += farWords;
        farVerify.stats.replayTicks += replayTicks;
        farVerify.recording = false;
        farVerify.projectionDirty = false;
        if (*mainContext.writer.buffer != farVerify.mainBuffer) {
            farVerify.stats.moved++;
        } else {
            u32 mainOffset = PortGpuWords(mainContext.writer);
            u32 mainWords = mainOffset >= farVerify.mainOffset ? mainOffset - farVerify.mainOffset : 0;
            u32 common = farWords < mainWords ? farWords : mainWords;
            u32 word = 0;
            while (word < common && farVerify.writerBuffer[word] == farVerify.mainBuffer[farVerify.mainOffset + word])
                word++;
            if (word == common && farWords == mainWords) {
                farVerify.stats.equal++;
            } else {
                farVerify.stats.mismatch++;
                if (farVerify.mismatchLogs < 8) {
                    farVerify.mismatchLogs++;
                    int record = -1;
                    if (word < farWords) {
                        ResetFarContext();
                        ReplayFarRecords(farVerify.context, farVerify.records, word, &record);
                    }
                    u32 farWord = word < farWords ? farVerify.writerBuffer[word] : 0;
                    u32 mainWord = word < mainWords ? farVerify.mainBuffer[farVerify.mainOffset + word] : 0;
                    char detail[160];
                    snprintf(detail, sizeof(detail),
                             "frame=%u record=%d word=%lu far=%08lx main=%08lx words=%lu/%lu", farVerify.frame,
                             record, (unsigned long)word, (unsigned long)farWord, (unsigned long)mainWord,
                             (unsigned long)farWords, (unsigned long)mainWords);
                    PortDiagEvent("far verify mismatch", detail);
                }
            }
        }
#endif
    } else {
        farVerify.recording = false;
        farVerify.projectionDirty = false;
    }
#ifdef GTASA_3DS_RUN_REPORTS
    if (farVerify.listMode && farVerify.listStats.frames >= 300)
        ReportFarList();
#endif
#ifdef GTASA_3DS_TEST_HARNESS
    if (farVerify.enabled && farVerify.stats.frames >= 300)
        ReportFarVerify();
#endif
}

bool PortRenderFarCanSubmitAtomic()
{
    return farVerify.recording && !farVerify.broken && !RENDER_DEBUG && PortRenderWorldReady() &&
           mainContext.direct.active && !mainContext.renderPassSet && !mainContext.colourFilter.pending &&
           mainContext.activeProgram == PROGRAM_WORLD && !mainContext.pedLightBound &&
           mainContext.native.scissorValid && mainContext.native.scissorMode == SCISSOR_OFF &&
           mainContext.direct.frame && mainContext.view.eyes == 1 && !mainContext.view.offscreenTarget &&
           !bottomPassActive && mainContext.dayNightBalance < 0.0f;
}

PortFarAtomicResult PortRenderSubmitFarAtomic(const PortFarAtomicRecord &record, bool cullBackface, RwUInt16 numMeshes,
                                              RwUInt32 numVertices, RwUInt32 totalIndices)
{
    static const RwRGBA WHITE_COLOR = {255, 255, 255, 255};
    static const RwRGBA OPAQUE_BLACK_COLOR = {0, 0, 0, 255};
    if (!PortRenderFarCanSubmitAtomic() || !numMeshes)
        return PORT_FAR_ATOMIC_REJECTED;
    if (!cullBackface && mainContext.state.cullMode != rwCULLMODECULLBACK)
        return PORT_FAR_ATOMIC_REJECTED;
    PortFarInstanceView inst;
    PortPipeGetFarInstanceView(record.instance, &inst);
    if (!inst.vertices || !inst.indices || !inst.meshes || !inst.numMeshes || inst.numMeshes > 4096)
        return PORT_FAR_ATOMIC_REJECTED;
    bool stateChanged = !farVerify.lastRecordedStateValid;
    if (!stateChanged) {
        farVerify.lastRecordedState.vertexAlpha = mainContext.state.vertexAlpha;
        stateChanged = memcmp(&mainContext.state, &farVerify.lastRecordedState, sizeof(RenderState)) != 0;
    }
    if (stateChanged) {
        void *stateSlot = FarReserve(FAR_RECORD_STATE, sizeof(RenderState));
        if (!stateSlot)
            return PORT_FAR_ATOMIC_REJECTED;
        memcpy(stateSlot, &mainContext.state, sizeof(RenderState));
        memcpy(&farVerify.lastRecordedState, &mainContext.state, sizeof(RenderState));
        farVerify.lastRecordedStateValid = true;
    }
    const u32 reserve = FAR_WORDS_PER_OBJECT_RESERVE + FAR_WORDS_PER_ATOMIC_FIRST_MESH +
                        (u32)(inst.numMeshes - 1u) * FAR_WORDS_PER_ATOMIC_EXTRA_MESH;
    const uint32_t payloadBytes =
        (uint32_t)(sizeof(FarAtomicSnapshotHeader) + (size_t)inst.numMeshes * sizeof(FarAtomicMeshSnapshot));
    uint8_t *raw = (uint8_t *)FarReserveWithBudget(FAR_RECORD_ATOMIC, payloadBytes, reserve, (u32)inst.numMeshes);
    if (!raw)
        return PORT_FAR_ATOMIC_REJECTED;
    FarAtomicSnapshotHeader *header = (FarAtomicSnapshotHeader *)raw;
    header->record = record;
    header->record.cullMode = cullBackface ? (RwUInt8)mainContext.state.cullMode : (RwUInt8)rwCULLMODECULLNONE;
    header->vertices = inst.vertices;
    header->indices = inst.indices;
    header->vertexPhysAddr = inst.vertexPhysAddr;
    header->indicesPhysAddr = inst.indicesPhysAddr;
    header->numVertices = inst.numVertices;
    header->vertexLayout = inst.vertexLayout;
    header->pack = inst.pack;
    header->normals = inst.normals ? 1 : 0;
    header->pad = 0;

    const bool textured = (record.flags & PORT_FAR_ATOMIC_TEXTURED) != 0;
    const bool modulate = (record.flags & PORT_FAR_ATOMIC_MODULATE) != 0;
    const bool unlitBuilding = (record.flags & PORT_FAR_ATOMIC_UNLIT_BUILDING) != 0;
    const bool unlitNotPrelit = (record.flags & PORT_FAR_ATOMIC_UNLIT_NOT_PRELIT) != 0;
    const bool trackVram = farVerify.listActive && farVerify.recording && frameActive;

    FarAtomicMeshSnapshot *dstMeshes = (FarAtomicMeshSnapshot *)(raw + sizeof(FarAtomicSnapshotHeader));
    RwUInt16 meshCount = 0;
    for (RwUInt16 i = 0; i < inst.numMeshes; i++) {
        const PortFarMeshView &source = inst.meshes[i];
        RpMaterial *material = source.material;
        if (!material || !source.numIndices)
            continue;
        RwRGBA color = modulate ? material->color : WHITE_COLOR;
        RwTexture *rwTex = textured ? material->texture : NULL;
        if (unlitBuilding)
            color = WHITE_COLOR;
        if (unlitNotPrelit) {
            rwTex = NULL;
            color = OPAQUE_BLACK_COLOR;
        }
        RwRaster *raster = rwTex ? RwTextureGetRaster(rwTex) : NULL;
        if (CameraTexture(raster) && !HasCameraCopy(raster) && !HasOffscreenTarget(raster)) {
            if (farVerify.listActive && farVerify.recording)
                mainContext.frameStats.cameraTextureDraws++;
            continue;
        }
        DrawTexture texture;
        texture.data = GetRasterData(raster);
        texture.filter = rwTex ? RwTextureGetFilterMode(rwTex) : rwFILTERLINEAR;
        texture.addressU = rwTex ? RwTextureGetAddressingU(rwTex) : rwTEXTUREADDRESSWRAP;
        texture.addressV = rwTex ? RwTextureGetAddressingV(rwTex) : rwTEXTUREADDRESSWRAP;
        if (trackVram && texture.data)
            NoteVramTextureUse(texture.data);
        FarAtomicMeshSnapshot &snap = dstMeshes[meshCount++];
        snap.firstIndex = source.firstIndex;
        snap.numIndices = source.numIndices;
        snap.primitive = source.primitive;
        snap.color = color;
        snap.surfaceAmbient = material->surfaceProps.ambient;
        snap.surfaceDiffuse = material->surfaceProps.diffuse;
        ResolveTexture(texture, snap.texture);
        snap.vertexAlpha = (source.vertexAlpha || material->color.alpha != 255) ? 1 : 0;
        snap.pad[0] = snap.pad[1] = snap.pad[2] = 0;
    }
    header->meshCount = meshCount;
    farVerify.atomicCount++;
    if (farVerify.listActive && farVerify.recording) {
        mainContext.objectValid = false;
        mainContext.frameStats.draws += meshCount;
        mainContext.frameStats.vertices += numVertices;
        mainContext.frameStats.indices += totalIndices;
        return PORT_FAR_ATOMIC_QUEUED;
    }
    return PORT_FAR_ATOMIC_VERIFY;
}

void PortRenderFarPauseRecording(bool paused)
{
    if (paused) {
        if (farVerify.recording && !farVerify.listActive) {
            farVerify.recording = false;
            farVerify.recordingPaused = true;
        }
    } else if (farVerify.recordingPaused) {
        farVerify.recordingPaused = false;
        if (!farVerify.broken)
            farVerify.recording = true;
    }
}

void PortRenderCollectFarList(void)
{
    if (farVerify.recording)
        FarBreak(FAR_BREAK_PART);
    else if (farVerify.recordingPaused)
        farVerify.broken = true;
    if (farVerify.listPending)
        CollectFarList();
}
