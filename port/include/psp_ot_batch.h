#ifndef RE4_PSP_OT_BATCH_H
#define RE4_PSP_OT_BATCH_H

enum { OT_BATCH_MAX = 512, OT_BATCH_CULLED = 0xFFFF };

typedef struct {
    float x, y, z;
} MeOtVec;

typedef struct {
    MeOtVec origin[2], normal[6], camera, look;
    float depthScale;
    unsigned bucketCount, count, ticket;
    struct {
        MeOtVec pos;
        float radius, zlimit;
    } sphere[OT_BATCH_MAX];
    unsigned short bucket[OT_BATCH_MAX] __attribute__((aligned(64)));
    unsigned done __attribute__((aligned(64)));
} MeOtBatch;

static inline float me_ot_depth(MeOtVec p, MeOtVec origin, MeOtVec n)
{
    return ((p.z - origin.z) * n.z) +
           (((p.x - origin.x) * n.x) + ((p.y - origin.y) * n.y));
}

// Same plane comparisons and depth bucket as AddOtWorldPosRadius.
static inline unsigned short me_ot_bucket(const MeOtBatch* batch, unsigned i)
{
    const MeOtVec pos = batch->sphere[i].pos;
    const float radius = batch->sphere[i].radius;
    const float zlimit = batch->sphere[i].zlimit;
    const float planeLimit = radius + 0.01f;
    for (unsigned plane = 0; plane < 6; ++plane) {
        if (me_ot_depth(pos, batch->origin[plane >= 3], batch->normal[plane]) > planeLimit)
            return OT_BATCH_CULLED;
    }
    float z = me_ot_depth(pos, batch->camera, batch->look);
    if (z + radius < zlimit) {
        if (zlimit != 0.0f) return OT_BATCH_CULLED;
        z = zlimit;
    }
    const unsigned short bucket = (unsigned short)(z * batch->depthScale);
    return bucket < batch->bucketCount ? bucket : batch->bucketCount - 1;
}

#ifdef __cplusplus
extern "C" {
#endif
MeOtBatch* me_ot_begin(void);
int me_ot_submit(MeOtBatch* batch);
int me_ot_ready(const MeOtBatch* batch);
#ifdef __cplusplus
}
#endif

#endif
