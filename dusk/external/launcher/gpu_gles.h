#ifndef GPU_GLES_H
#define GPU_GLES_H
#include <stdint.h>

typedef struct {
    uint32_t surf_off, surf_pitch, surf_w, surf_h;
    uint32_t prim_mode, first, count;
    int indexed, is3d;
    uint32_t idx_off, idx_dma;
    uint32_t tex_off, tex_fmt, tex_wh, tex_pitch;
    const uint8_t *tex_ptr;
    uint32_t tex_bytes;
    const uint32_t *voff, *vfmt;
    const uint32_t *vp_prog; // [512][4]
    uint32_t vp_start, vp_gen;
    const float *vp_const;   // [468][4]
    uint32_t *vp_dirty_lo, *vp_dirty_hi;
    uint32_t display0, display1;
    uint32_t alpha_en, alpha_func, alpha_ref;
    uint32_t blend_en, blend_s, blend_d;
    uint32_t depth_en, depth_func, depth_write;
    uint8_t *vram;
    uint32_t vram_size;
    uint8_t *(*io_ptr)(uint32_t off, uint32_t bytes);
    uint8_t *(*vptr_slow)(uint32_t attr, uint32_t idx);
    uint32_t (*vidx_slow)(uint32_t pos, int indexed);
    const uint8_t *fp_ptr;
    uint32_t fp_addr, fp_bytes;
    uint32_t blend_sa, blend_da, blend_eq, color_mask;
    uint32_t tex1_off, tex1_fmt, tex1_wh, tex1_pitch;
    const uint8_t *tex1_ptr;
    uint32_t tex1_bytes;
} GpuGlesDraw;

void gpu_gles_set_window(void *native_win);
void gpu_gles_clear(uint8_t *vram, uint32_t vram_size, uint32_t surf_off, uint32_t surf_w,
                    uint32_t surf_h, uint32_t surf_pitch, uint32_t cm, uint32_t clear_val);
void gpu_gles_yuv_blit(uint8_t *vram, uint32_t vram_size, uint32_t surf_off,
                       const uint8_t *Y, uint32_t yp, const uint8_t *U, uint32_t up,
                       const uint8_t *V, uint32_t vp);
void gpu_gles_blit(uint8_t *vram, uint32_t vram_size, uint32_t dst_off, uint32_t src_off,
                   uint32_t w, uint32_t h);
void gpu_gles_draw(const GpuGlesDraw *d);
int gpu_gles_present(uint8_t *vram, uint32_t vram_size, uint32_t disp_off, uint32_t w, uint32_t h);
void gpu_gles_stats(uint32_t *draws, uint32_t *vbo_hits, uint32_t *tex_hits, uint32_t *shaders);
#endif
