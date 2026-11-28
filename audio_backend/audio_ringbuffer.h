#ifndef AUDIO_RINGBUFFER_H
#define AUDIO_RINGBUFFER_H

#include <stdatomic.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdlib.h>

// Lock-free Single-Producer Single-Consumer (SPSC) ring buffer for real-time audio
typedef struct {
    float *buffer;
    uint32_t capacity; // Must be power of 2
    uint32_t mask;
    atomic_uint write_idx;
    atomic_uint read_idx;
} AudioRingBuffer;

static inline bool ringbuffer_init(AudioRingBuffer *rb, uint32_t capacity_pow2) {
    // Ensure power of 2
    uint32_t cap = 1;
    while (cap < capacity_pow2) cap <<= 1;
    rb->buffer = (float *)calloc(cap, sizeof(float));
    if (!rb->buffer) return false;
    rb->capacity = cap;
    rb->mask = cap - 1;
    atomic_init(&rb->write_idx, 0);
    atomic_init(&rb->read_idx, 0);
    return true;
}

static inline void ringbuffer_free(AudioRingBuffer *rb) {
    if (rb->buffer) {
        free(rb->buffer);
        rb->buffer = NULL;
    }
}

static inline void ringbuffer_reset(AudioRingBuffer *rb) {
    atomic_store_explicit(&rb->write_idx, 0, memory_order_release);
    atomic_store_explicit(&rb->read_idx, 0, memory_order_release);
    if (rb->buffer) {
        memset(rb->buffer, 0, rb->capacity * sizeof(float));
    }
}

static inline uint32_t ringbuffer_available_read(const AudioRingBuffer *rb) {
    uint32_t w = atomic_load_explicit(&rb->write_idx, memory_order_acquire);
    uint32_t r = atomic_load_explicit(&rb->read_idx, memory_order_relaxed);
    return w - r;
}

static inline uint32_t ringbuffer_available_write(const AudioRingBuffer *rb) {
    uint32_t w = atomic_load_explicit(&rb->write_idx, memory_order_relaxed);
    uint32_t r = atomic_load_explicit(&rb->read_idx, memory_order_acquire);
    return rb->capacity - (w - r);
}

static inline uint32_t ringbuffer_write(AudioRingBuffer *rb, const float *data, uint32_t count) {
    uint32_t avail = ringbuffer_available_write(rb);
    if (count > avail) count = avail;
    if (count == 0) return 0;

    uint32_t w = atomic_load_explicit(&rb->write_idx, memory_order_relaxed);
    for (uint32_t i = 0; i < count; i++) {
        rb->buffer[(w + i) & rb->mask] = data[i];
    }
    atomic_store_explicit(&rb->write_idx, w + count, memory_order_release);
    return count;
}

static inline uint32_t ringbuffer_read(AudioRingBuffer *rb, float *out, uint32_t count) {
    uint32_t avail = ringbuffer_available_read(rb);
    if (count > avail) count = avail;
    if (count == 0) return 0;

    uint32_t r = atomic_load_explicit(&rb->read_idx, memory_order_relaxed);
    for (uint32_t i = 0; i < count; i++) {
        out[i] = rb->buffer[(r + i) & rb->mask];
    }
    atomic_store_explicit(&rb->read_idx, r + count, memory_order_release);
    return count;
}

#endif // AUDIO_RINGBUFFER_H
