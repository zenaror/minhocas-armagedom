#include "present_gxm.h"
#include "display_mode.h"
#include "gxm_shaders/texture.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <psp2/gxm.h>
#include <psp2/display.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

namespace {
constexpr unsigned width = VITA_GAME_WIDTH, height = VITA_GAME_HEIGHT, row_bytes = width * 4;
constexpr unsigned screen_width = 960, screen_height = 544;
constexpr unsigned output_width = VITA_ASPECT_PROBE ? screen_width : width;
constexpr unsigned output_height = VITA_ASPECT_PROBE ? screen_height : height;
constexpr unsigned left = (screen_width - output_width) / 2, top = (screen_height - output_height) / 2;
static_assert(!VITA_ASPECT_PROBE || width * screen_height == height * screen_width);
constexpr unsigned page = 4096;
constexpr unsigned texture_bytes = row_bytes * height;
constexpr unsigned patch_bytes = 64 * 1024;
constexpr unsigned depth_pitch = (screen_width + SCE_GXM_TILE_SIZEX - 1) & ~(SCE_GXM_TILE_SIZEX - 1);
constexpr unsigned depth_rows = (screen_height + SCE_GXM_TILE_SIZEY - 1) & ~(SCE_GXM_TILE_SIZEY - 1);
constexpr auto gpu_read_write = static_cast<SceGxmMemoryAttribFlags>(
    SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE);

struct Allocation {
    SceUID uid = -1;
    void *data = nullptr;
    unsigned offset = 0;
    enum class Kind { memory, vertex_usse, fragment_usse } kind = Kind::memory;
    bool mapped = false;

    int allocate(unsigned bytes, Kind type = Kind::memory,
                 SceGxmMemoryAttribFlags access = SCE_GXM_MEMORY_ATTRIB_READ)
    {
        kind = type;
        bytes = (bytes + page - 1) & ~(page - 1);
        uid = sceKernelAllocMemBlock("wa_gxm", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                     bytes, nullptr);
        if (uid < 0)
            return uid;
        int result = sceKernelGetMemBlockBase(uid, &data);
        if (result < 0)
            return result;
        switch (kind) {
        case Kind::memory:
            result = sceGxmMapMemory(data, bytes, access);
            break;
        case Kind::vertex_usse:
            result = sceGxmMapVertexUsseMemory(data, bytes, &offset);
            break;
        case Kind::fragment_usse:
            result = sceGxmMapFragmentUsseMemory(data, bytes, &offset);
            break;
        }
        mapped = result == 0;
        return result;
    }

    void release()
    {
        if (mapped) {
            switch (kind) {
            case Kind::memory: sceGxmUnmapMemory(data); break;
            case Kind::vertex_usse: sceGxmUnmapVertexUsseMemory(data); break;
            case Kind::fragment_usse: sceGxmUnmapFragmentUsseMemory(data); break;
            }
        }
        if (uid >= 0)
            sceKernelFreeMemBlock(uid);
        *this = {};
    }
};

struct Vertex { float x, y, z, u, v; };
struct Geometry {
    Vertex bars[4];
    Vertex game[4];
    uint16_t indices[4];
};
constexpr std::array<float, 16> identity{
    1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1,
};
constexpr float x_edge = float(output_width) / screen_width;
constexpr float y_edge = float(output_height) / screen_height;
constexpr Geometry geometry_data{
    {{-1, 1, .5f, 0, 0}, {1, 1, .5f, 1, 0}, {-1, -1, .5f, 0, 1}, {1, -1, .5f, 1, 1}},
    {{-x_edge, y_edge, .5f, 0, 0}, {x_edge, y_edge, .5f, 1, 0},
     {-x_edge, -y_edge, .5f, 0, 1}, {x_edge, -y_edge, .5f, 1, 1}},
    {0, 1, 2, 3},
};

bool initialized;
void *mapped_scanout;
void *host_memory;
Allocation staging, geometry, vdm, vertex_ring, fragment_ring, fragment_usse;
Allocation patch_storage, patch_vertex, patch_fragment, depth_memory;
SceGxmContext *context;
SceGxmRenderTarget *render_target;
SceGxmShaderPatcher *patcher;
SceGxmShaderPatcherId vertex_id, fragment_id;
SceGxmVertexProgram *vertex_program;
SceGxmFragmentProgram *fragment_program;
const SceGxmProgramParameter *matrix_parameter;
SceGxmTexture image_texture, indexed_texture, black_texture;
uint32_t *indexed_palette;
SceGxmColorSurface surfaces[2];
SceGxmDepthStencilSurface depth_surface;
uint32_t *scanout_slots[2];
bool verified[2][2], retried_readback[2][2];

struct ReadbackPixel {
    unsigned position;
    uint32_t color;
};
using Readback = std::array<ReadbackPixel, 11>;

Readback readback_expected(const uint8_t *source, int pitch)
{
    Readback pixels{};
    auto sample = [&](unsigned x, unsigned y) {
        const unsigned source_x = (2 * x + 1) * width / (2 * output_width);
        const unsigned source_y = (2 * y + 1) * height / (2 * output_height);
        const uint8_t *pixel = source + source_y * pitch + source_x * 4;
        return ReadbackPixel{(top + y) * screen_width + left + x,
            0xff000000u | (uint32_t(pixel[0]) << 16) | (uint32_t(pixel[1]) << 8) | pixel[2]};
    };
    if (VITA_ASPECT_PROBE) {
        pixels[0] = sample(screen_width - 1, 0);
        pixels[1] = sample(0, screen_height - 1);
    } else {
        pixels[0] = {0, 0xff000000};
        pixels[1] = {screen_width * screen_height - 1, 0xff000000};
    }
    size_t i = 2;
    for (unsigned y : {0u, 91u, output_height - 1}) {
        for (unsigned x : {0u, 187u, output_width - 1})
            pixels[i++] = sample(x, y);
    }
    return pixels;
}

Readback readback_expected_indexed(const VitaGxmIndexedInput &input)
{
    Readback pixels{};
    auto sample = [&](unsigned x, unsigned y) {
        const unsigned source_x = (2 * x + 1) * width / (2 * output_width);
        const unsigned source_y = (2 * y + 1) * height / (2 * output_height);
        const uint32_t lut = input.palette[input.pixels[source_y * input.pitch + source_x]];
        return ReadbackPixel{(top + y) * screen_width + left + x,
            0xff000000u | ((lut & 0xffu) << 16) | (lut & 0xff00u) | ((lut >> 16) & 0xffu)};
    };
    if (VITA_ASPECT_PROBE) {
        pixels[0] = sample(screen_width - 1, 0);
        pixels[1] = sample(0, screen_height - 1);
    } else {
        pixels[0] = {0, 0xff000000};
        pixels[1] = {screen_width * screen_height - 1, 0xff000000};
    }
    size_t i = 2;
    for (unsigned y : {0u, 91u, output_height - 1}) {
        for (unsigned x : {0u, 187u, output_width - 1})
            pixels[i++] = sample(x, y);
    }
    return pixels;
}

bool verify_pixels(unsigned slot, const Readback &expected)
{
    const auto *out = scanout_slots[slot];
    for (const auto &pixel : expected) {
        if (out[pixel.position] != pixel.color)
            return false;
    }
    return true;
}

struct GxmQueue {
    volatile unsigned int *notification_address = nullptr;
    SceUID wake = -1, done = -1, thread = -1;
    std::atomic<uint32_t> published{}, completed{}, may_present{};
    uint32_t generation = 0;
    unsigned slot = 0;
    uint64_t submitted = 0, callback_us = 0;
    int result = 0, vcount = -1;
    Readback expected{};
    bool pending = false;
} queue;

void no_display_queue(const void *) {}

int complete_queued_scene(SceSize, void *)
{
    while (sceKernelWaitSema(queue.wake, 1, nullptr) == 0) {
        const uint32_t generation = queue.published.load(std::memory_order_acquire);
        if (!generation)
            return 0;

        const SceGxmNotification notification{queue.notification_address, generation};
        const int wait_result = sceGxmNotificationWait(&notification);
        queue.callback_us = sceKernelGetSystemTimeWide() - queue.submitted;
        queue.result = wait_result == 0 && *notification.address == notification.value &&
                verify_pixels(queue.slot, queue.expected) ? 0 : vita_gxm_queue_failed;
        if (queue.result == 0) {
            const SceDisplayFrameBuf frame{sizeof(SceDisplayFrameBuf), scanout_slots[queue.slot],
                screen_width, SCE_DISPLAY_PIXELFORMAT_A8B8G8R8, screen_width, screen_height};
            queue.vcount = sceDisplayGetVcount();
            uint32_t authorization = generation;
            // A timeout can revoke an unclaimed Set. An already authorized
            // call may complete later, so neither slot is recycled on error.
            queue.result = queue.vcount >= 0 &&
                    queue.may_present.compare_exchange_strong(authorization, 0, std::memory_order_acq_rel)
                ? sceDisplaySetFrameBuf(&frame, SCE_DISPLAY_SETBUF_NEXTFRAME) : vita_gxm_queue_failed;
        }
        queue.completed.store(generation, std::memory_order_release);
        sceKernelSignalSema(queue.done, 1);
    }
    return vita_gxm_queue_failed;
}

bool close_queue()
{
    if (queue.thread >= 0) {
        queue.published.store(0, std::memory_order_release);
        if (sceKernelSignalSema(queue.wake, 1) != 0)
            return false;
        SceUInt timeout = 250000;
        if (sceKernelWaitThreadEnd(queue.thread, nullptr, &timeout) != 0)
            return false;
        sceKernelDeleteThread(queue.thread);
        queue.thread = -1;
    }
    if (queue.done >= 0) {
        sceKernelDeleteSema(queue.done);
        queue.done = -1;
    }
    if (queue.wake >= 0) {
        sceKernelDeleteSema(queue.wake);
        queue.wake = -1;
    }
    queue.notification_address = nullptr;
    return true;
}

void open_queue()
{
    queue.notification_address = sceGxmGetNotificationRegion();
    if (!queue.notification_address)
        return;
    queue.generation = *queue.notification_address;
    queue.wake = sceKernelCreateSema("wa_gxm_wake", 0, 0, 1, nullptr);
    queue.done = sceKernelCreateSema("wa_gxm_done", 0, 0, 1, nullptr);
    if (queue.wake >= 0 && queue.done >= 0) {
        constexpr int priority = 0x10000100;
        queue.thread = sceKernelCreateThread("wa_gxm_finish", complete_queued_scene, priority,
                                            SCE_KERNEL_64KiB, 0, 0, nullptr);
        if (queue.thread >= 0) {
            if (sceKernelStartThread(queue.thread, 0, nullptr) == 0)
                return;
            sceKernelDeleteThread(queue.thread);
            queue.thread = -1;
        }
    }
    close_queue();
}

void *patch_alloc(void *, unsigned bytes) { return malloc(bytes); }
void patch_free(void *, void *memory) { free(memory); }

int initialize(void *framebuffers, unsigned slot_bytes, bool allow_indexed, bool allow_queue)
{
    SceGxmInitializeParams params{};
    params.displayQueueMaxPendingCount = 2;
    params.displayQueueCallback = no_display_queue;
    params.displayQueueCallbackDataSize = sizeof(unsigned);
    params.parameterBufferSize = 4 * 1024 * 1024;
    int rc = sceGxmInitialize(&params);
    if (rc < 0)
        return rc;
    initialized = true;
    rc = sceGxmMapMemory(framebuffers, 2 * slot_bytes, gpu_read_write);
    if (rc < 0)
        return rc;
    mapped_scanout = framebuffers;

    using Kind = Allocation::Kind;
    if ((rc = staging.allocate(texture_bytes + page)) < 0 ||
        (rc = geometry.allocate(sizeof(Geometry))) < 0 ||
        (rc = vdm.allocate(SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE)) < 0 ||
        (rc = vertex_ring.allocate(SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE)) < 0 ||
        (rc = fragment_ring.allocate(SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE)) < 0 ||
        (rc = fragment_usse.allocate(SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE, Kind::fragment_usse)) < 0 ||
        (rc = depth_memory.allocate(depth_pitch * depth_rows * 4, Kind::memory, gpu_read_write)) < 0 ||
        (rc = patch_storage.allocate(patch_bytes, Kind::memory, gpu_read_write)) < 0 ||
        (rc = patch_vertex.allocate(patch_bytes, Kind::vertex_usse)) < 0 ||
        (rc = patch_fragment.allocate(patch_bytes, Kind::fragment_usse)) < 0)
        return rc;
    rc = sceGxmDepthStencilSurfaceInit(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
        SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, depth_pitch, depth_memory.data, nullptr);
    if (rc < 0)
        return rc;
    memcpy(geometry.data, &geometry_data, sizeof(Geometry));
    auto *black = static_cast<uint8_t *>(staging.data) + texture_bytes;
    memset(black, 0, 64);
    if ((rc = sceGxmTextureInitLinearStrided(&image_texture, staging.data,
               SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1RGB, width, height, row_bytes)) < 0 ||
        (rc = sceGxmTextureSetMagFilter(&image_texture, SCE_GXM_TEXTURE_FILTER_POINT)) < 0 ||
        (rc = sceGxmTextureInitLinear(&black_texture, black,
               SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1RGB, 8, 1, 0)) < 0)
        return rc;
    if (allow_indexed) {
        // Both formats reuse staging; the synchronous Finish releases it.
        // The LUT lives after the immutable black texture, within the extra page.
        indexed_palette = reinterpret_cast<uint32_t *>(black + SCE_GXM_PALETTE_ALIGNMENT);
        if ((rc = sceGxmTextureInitLinearStrided(&indexed_texture, staging.data,
                    SCE_GXM_TEXTURE_FORMAT_P8_ABGR, width, height, width)) < 0 ||
            (rc = sceGxmTextureSetMagFilter(&indexed_texture, SCE_GXM_TEXTURE_FILTER_POINT)) < 0 ||
            (rc = sceGxmTextureSetPalette(&indexed_texture, indexed_palette)) < 0)
            indexed_palette = nullptr;
    }

    host_memory = malloc(SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE);
    if (!host_memory)
        return -1;
    SceGxmContextParams cp{};
    cp.hostMem = host_memory;
    cp.hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE;
    cp.vdmRingBufferMem = vdm.data;
    cp.vdmRingBufferMemSize = SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE;
    cp.vertexRingBufferMem = vertex_ring.data;
    cp.vertexRingBufferMemSize = SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE;
    cp.fragmentRingBufferMem = fragment_ring.data;
    cp.fragmentRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE;
    cp.fragmentUsseRingBufferMem = fragment_usse.data;
    cp.fragmentUsseRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE;
    cp.fragmentUsseRingBufferOffset = fragment_usse.offset;
    if ((rc = sceGxmCreateContext(&cp, &context)) < 0)
        return rc;

    SceGxmRenderTargetParams rt{};
    rt.width = screen_width;
    rt.height = screen_height;
    rt.scenesPerFrame = 1;
    rt.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
    rt.driverMemBlock = -1;
    if ((rc = sceGxmCreateRenderTarget(&rt, &render_target)) < 0)
        return rc;
    for (unsigned slot = 0; slot < 2; ++slot) {
        auto *target = static_cast<uint8_t *>(framebuffers) + slot * slot_bytes;
        scanout_slots[slot] = reinterpret_cast<uint32_t *>(target);
        if ((rc = sceGxmColorSurfaceInit(&surfaces[slot], SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                          SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                          SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                          screen_width, screen_height, screen_width, target)) < 0)
            return rc;
    }

    SceGxmShaderPatcherParams pp{};
    pp.hostAllocCallback = patch_alloc;
    pp.hostFreeCallback = patch_free;
    pp.bufferMem = patch_storage.data;
    pp.bufferMemSize = patch_bytes;
    pp.vertexUsseMem = patch_vertex.data;
    pp.vertexUsseMemSize = patch_bytes;
    pp.vertexUsseOffset = patch_vertex.offset;
    pp.fragmentUsseMem = patch_fragment.data;
    pp.fragmentUsseMemSize = patch_bytes;
    pp.fragmentUsseOffset = patch_fragment.offset;
    if ((rc = sceGxmShaderPatcherCreate(&pp, &patcher)) < 0)
        return rc;
    const auto *vs = reinterpret_cast<const SceGxmProgram *>(texture_vertex_gxp);
    const auto *fs = reinterpret_cast<const SceGxmProgram *>(texture_fragment_gxp);
    const auto *position = sceGxmProgramFindParameterByName(vs, "aPosition");
    const auto *uv = sceGxmProgramFindParameterByName(vs, "aTexcoord");
    matrix_parameter = sceGxmProgramFindParameterByName(vs, "wvp");
    if (!position || !uv || !matrix_parameter)
        return -1;
    SceGxmVertexAttribute attributes[2]{};
    attributes[0].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
    attributes[0].componentCount = 3;
    attributes[0].regIndex = sceGxmProgramParameterGetResourceIndex(position);
    attributes[1].offset = offsetof(Vertex, u);
    attributes[1].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
    attributes[1].componentCount = 2;
    attributes[1].regIndex = sceGxmProgramParameterGetResourceIndex(uv);
    const SceGxmVertexStream stream{sizeof(Vertex), SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
    if ((rc = sceGxmShaderPatcherRegisterProgram(patcher, vs, &vertex_id)) < 0 ||
        (rc = sceGxmShaderPatcherRegisterProgram(patcher, fs, &fragment_id)) < 0 ||
        (rc = sceGxmShaderPatcherCreateVertexProgram(patcher, vertex_id, attributes, 2,
                                                   &stream, 1, &vertex_program)) < 0 ||
        (rc = sceGxmShaderPatcherCreateFragmentProgram(patcher, fragment_id,
             SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE, nullptr,
             vs, &fragment_program)) < 0)
        return rc;
    if (allow_queue)
        open_queue();
    return 0;
}

} // namespace

int vita_gxm_init(void *framebuffers, unsigned slot_bytes, bool allow_indexed, bool allow_queue)
{
    const int rc = initialize(framebuffers, slot_bytes, allow_indexed, allow_queue);
    if (rc < 0)
        vita_gxm_shutdown();
    return rc;
}

bool vita_gxm_indexed_reference;

int vita_gxm_copy(unsigned slot, const uint8_t *source, int pitch, VitaGxmTiming &timing,
                  const VitaGxmIndexedInput *indexed, bool enqueue)
{
    if (queue.pending || (indexed && !indexed_palette))
        return -1;
    enqueue = enqueue && indexed && verified[1][slot] && queue.thread >= 0;
    const uint64_t start = sceKernelGetSystemTimeWide();
    const unsigned bytes = indexed ? width : row_bytes;
    const size_t stride = indexed ? indexed->pitch : static_cast<unsigned>(pitch);
    const auto *input = indexed ? indexed->pixels : source;
    auto *destination = static_cast<uint8_t *>(staging.data);
    if (stride == bytes) {
        memcpy(destination, input, bytes * height);
    } else {
        for (unsigned y = 0; y < height; ++y)
            memcpy(destination + y * bytes, input + y * stride, bytes);
    }
    if (indexed) {
        for (unsigned i = 0; i < 256; ++i)
            indexed_palette[i] = 0xff000000u | (__builtin_bswap32(indexed->palette[i]) >> 8);
    }

    const uint64_t staged = sceKernelGetSystemTimeWide();
    timing.staging = staged - start;
    int rc = sceGxmBeginScene(context, 0, render_target, nullptr, nullptr, nullptr,
                              &surfaces[slot], &depth_surface);
    if (rc < 0)
        return rc;
    sceGxmSetCullMode(context, SCE_GXM_CULL_NONE);
    sceGxmSetFrontDepthFunc(context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetVertexProgram(context, vertex_program);
    sceGxmSetFragmentProgram(context, fragment_program);
    const auto *mesh = static_cast<const Geometry *>(geometry.data);
    void *uniforms = nullptr;
    rc = sceGxmReserveVertexDefaultUniformBuffer(context, &uniforms);
    if (rc == 0)
        rc = sceGxmSetUniformDataF(uniforms, matrix_parameter, 0, identity.size(), identity.data());
    auto draw = [&](const SceGxmTexture &texture, const Vertex *vertices) {
        int result = sceGxmSetFragmentTexture(context, 0, &texture);
        if (result == 0)
            result = sceGxmSetVertexStream(context, 0, vertices);
        if (result == 0)
            result = sceGxmDraw(context, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, mesh->indices, 4);
        return result;
    };
    if (rc == 0)
        rc = draw(black_texture, mesh->bars);
    if (rc == 0)
        rc = draw(indexed ? indexed_texture : image_texture, mesh->game);
    SceGxmNotification notification{};
    if (enqueue && rc == 0) {
        if (++queue.generation == 0)
            ++queue.generation;
        notification = {queue.notification_address, queue.generation};
        queue.expected = indexed && vita_gxm_indexed_reference ? readback_expected_indexed(*indexed)
            : readback_expected(source, pitch);
    }
    const int end = sceGxmEndScene(context, nullptr, notification.address ? &notification : nullptr);
    const uint64_t submitted = sceKernelGetSystemTimeWide();
    timing.draw = submitted - staged;
    if (notification.address && end == 0) {
        queue.slot = slot;
        queue.submitted = submitted;
        queue.pending = true;
        queue.may_present.store(queue.generation, std::memory_order_relaxed);
        queue.published.store(queue.generation, std::memory_order_release);
        if (sceKernelSignalSema(queue.wake, 1) == 0)
            return vita_gxm_queued;
        // A failed wake cannot release a scene that was already submitted.
        queue.may_present.store(0, std::memory_order_release);
        sceGxmFinish(context);
        return vita_gxm_queue_failed;
    }
    sceGxmFinish(context);
    timing.finish = sceKernelGetSystemTimeWide() - submitted;
    if (rc < 0 || end < 0)
        return rc < 0 ? rc : end;
    auto &verified_format = verified[bool(indexed)][slot];
    auto &retried_format = retried_readback[bool(indexed)][slot];
    if (indexed || !verified_format) {
        if (verify_pixels(slot, indexed && vita_gxm_indexed_reference ? readback_expected_indexed(*indexed)
                : readback_expected(source, pitch))) {
            verified_format = true;
        } else {
            if (verified_format || retried_format)
                return -2;
            // Readback on the first submission may be stale on Vita3K.
            // The caller rebuilds this frame through the regular presenter.
            retried_format = true;
            return vita_gxm_retry_readback;
        }
    }
    return 0;
}

int vita_gxm_collect_queued(int &vcount, uint64_t &callback_us)
{
    if (!queue.pending)
        return vita_gxm_queue_failed;
    SceUInt timeout = 250000;
    const int wait_result = sceKernelWaitSema(queue.done, 1, &timeout);
    if (wait_result != 0 || queue.completed.load(std::memory_order_acquire) != queue.generation) {
        uint32_t authorization = queue.generation;
        queue.may_present.compare_exchange_strong(authorization, 0, std::memory_order_acq_rel);
        return wait_result != 0 ? wait_result : vita_gxm_queue_failed;
    }
    queue.pending = false;
    vcount = queue.vcount;
    callback_us = queue.callback_us;
    return queue.result;
}

void vita_gxm_shutdown()
{
    // Keep allocations live if a failed queue operation left its owner unknown.
    if (queue.pending || !close_queue())
        return;
    indexed_palette = nullptr;
    if (context)
        sceGxmFinish(context);
    if (patcher) {
        if (fragment_program)
            sceGxmShaderPatcherReleaseFragmentProgram(patcher, fragment_program);
        if (vertex_program)
            sceGxmShaderPatcherReleaseVertexProgram(patcher, vertex_program);
        if (fragment_id)
            sceGxmShaderPatcherUnregisterProgram(patcher, fragment_id);
        if (vertex_id)
            sceGxmShaderPatcherUnregisterProgram(patcher, vertex_id);
        sceGxmShaderPatcherDestroy(patcher);
        patcher = nullptr;
    }
    if (render_target) {
        sceGxmDestroyRenderTarget(render_target);
        render_target = nullptr;
    }
    if (context) {
        sceGxmDestroyContext(context);
        context = nullptr;
    }
    free(host_memory);
    host_memory = nullptr;
    for (Allocation *allocation : {&patch_fragment, &patch_vertex, &patch_storage, &depth_memory, &fragment_usse,
                                    &fragment_ring, &vertex_ring, &vdm, &geometry, &staging})
        allocation->release();
    if (mapped_scanout) {
        sceGxmUnmapMemory(mapped_scanout);
        mapped_scanout = nullptr;
    }
    if (initialized) {
        sceGxmTerminate();
        initialized = false;
    }
}
