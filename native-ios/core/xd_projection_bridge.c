#include "runtime_core.h"
#include <stdlib.h>

static void *projected_camera;

float orre_xd_matrix_read(uint32_t address);
void *GScameraGetActiveCamera(void);
void orre_xd_original_GScameraLoadCameraMatrix(void *, int32_t);
void orre_xd_original_GScameraLoadActiveCameraMatrix(int32_t);
void orre_xd_original_GScameraLoadProjection(void *, void *);

int colo_xd_camera_in_part(void) {
    if (!projected_camera) return 0;
    OrreRuntime *runtime = orre_runtime_current();
    const unsigned char *camera = runtime ? orre_guest_checked(runtime->window, projected_camera, 0x124, NULL) : NULL;
    if (!camera) abort();
    if ((camera[0x123] & 3) != 3) return 0;
    const uint32_t object = orre_read_be32(camera + 0x08);
    if (!object) return 0;
    if (!orre_guest_pointer(runtime->window, object, 0x14)) abort();
    return orre_xd_matrix_read(object + 0x10) - orre_xd_matrix_read(object + 0x0c) < 638.0f;
}

void GScameraLoadCameraMatrix(void *camera, int32_t layer) {
    void *previous = projected_camera;
    projected_camera = camera ? camera : GScameraGetActiveCamera();
    orre_xd_original_GScameraLoadCameraMatrix(camera, layer);
    projected_camera = previous;
}

void GScameraLoadActiveCameraMatrix(int32_t layer) {
    void *previous = projected_camera;
    projected_camera = GScameraGetActiveCamera();
    orre_xd_original_GScameraLoadActiveCameraMatrix(layer);
    projected_camera = previous;
}

void GScameraLoadProjection(void *camera, void *layer) {
    void *previous = projected_camera;
    projected_camera = camera;
    orre_xd_original_GScameraLoadProjection(camera, layer);
    projected_camera = previous;
}
