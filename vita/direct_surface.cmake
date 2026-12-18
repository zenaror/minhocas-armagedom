# The Vita presenter consumes the original surface bytes synchronously.
# Keep lock pairing and revisions for CPU display surfaces, while allowing
# the profile to bypass the desktop compositor's write records.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_LIST_FILE}")
function(vita_direct_surface_replace original replacement)
  string(FIND "${source}" "${original}" position)
  if(position LESS 0)
    message(FATAL_ERROR "DirectDraw source no longer matches the Vita display profile")
  endif()
  string(REPLACE "${original}" "${replacement}" source "${source}")
  set(source "${source}" PARENT_SCOPE)
endfunction()

vita_direct_surface_replace([=[
struct LockShadow {
]=] [=[
bool vita_menu_primary(const ComObj *s) {
    return VITA_ASPECT_PROBE && s->is_primary && s->bpp == 32 &&
        s->width == VITA_MENU_WIDTH && s->height == VITA_MENU_HEIGHT;
}

bool vita_direct_surface(const ComObj *s, const int32_t r[4]) {
    const bool menu = vita_menu_primary(s) && !s->dc_handle && !host_d3d_legacy_writeback();
    const bool direct = menu || vita_perf.direct_surface || (s->is_primary && s->width == VITA_GAME_WIDTH &&
        s->height == VITA_GAME_HEIGHT && vita_normal_indexed_present());
    return direct && s->bpp == 32 && !s->texture_handle &&
        !s->lock_count && !s->retained_pointer && r[0] == 0 && r[1] == 0 &&
        r[2] == (int32_t)s->width && r[3] == (int32_t)s->height &&
        !(s->caps & (DDSCAPS_TEXTURE | DDSCAPS_3DDEVICE)) &&
        (s->is_primary || (s->caps & DDSCAPS_BACKBUFFER));
}

struct LockShadow {
    bool direct_write = false;
]=])
vita_direct_surface_replace([=[
        sh.r[i] = r[i];
    // The region's "before" is the baseline]=] [=[
        sh.r[i] = r[i];
    if (guest_pointer && vita_direct_surface(s, r)) {
        sh.direct_write = true;
        return;
    }
    // The region's "before" is the baseline]=])
vita_direct_surface_replace([=[
    if (!sh.armed)
        return false;
]=] [=[
    if (sh.direct_write) {
        const bool wrote = s->pixels && s->pixels == sh.lock_ptr && s->bpp == sh.bpp;
        // A later partial/GDI lock must snapshot the current pixels.
        if (wrote && vita_menu_primary(s))
            baselines().erase(s->id);
        return wrote;
    }
    if (!sh.armed)
        return false;
]=])
vita_direct_surface_replace([=[
    if (!(arg(c, 3) & DDLOCK_READONLY))
        s->retained_pointer = true;
]=] [=[
    if (!(arg(c, 3) & DDLOCK_READONLY) && !vita_direct_surface(s, r))
        s->retained_pointer = true;
]=])


set(source "#include <display_mode.h>\n#include <indexed_present.h>\n${source}")
vita_direct_surface_replace([=[
    if (!s->lock_count) {
        surface_pixels_changed(s);
        // The diff published]=] [=[
    if (!s->lock_count) {
        const int32_t full[] = {0, 0, (int32_t)s->width, (int32_t)s->height};
        const bool indexed = wrote && s->is_primary && s->width == VITA_GAME_WIDTH && s->height == VITA_GAME_HEIGHT &&
            vita_direct_surface(s, full) && !host_d3d_legacy_writeback() &&
            vita_p8_begin_present(c, s->pixels, s->pitch);
        surface_pixels_changed(s);
        if (indexed)
            vita_p8_end_present();
        // The diff published]=])

# Observe DirectDraw CPU-access boundaries without changing their behavior.
string(REPLACE "d3d_read_surface(" "vita_observe_d3d_read(" source "${source}")
vita_direct_surface_replace([=[
struct LockShadow {
]=] [=[
static void vita_observe_d3d_read(ComObj *surface, const int32_t *rect, HostReadReason reason) {
    if (surface)
        vita_p8_audit_read(surface->pixels, reason);
    d3d_read_surface(surface, rect, reason);
}

struct LockShadow {
]=])
vita_direct_surface_replace([=[
    note_lock_access(arg(c, 3));
]=] [=[
    vita_p8_audit_lock(c, s->pixels, arg(c, 3),
        r[0] == 0 && r[1] == 0 && r[2] == (int32_t)s->width && r[3] == (int32_t)s->height);
    note_lock_access(arg(c, 3));
]=])
