#ifndef RE4_PSP_SAT_BATCH_H
#define RE4_PSP_SAT_BATCH_H

enum { SAT_BATCH_NODES = 1024, SAT_BATCH_REGIONS = 24 };

typedef struct {
    float minX, maxX, minZ, maxZ;
} MeSatBounds;

typedef struct {
    MeSatBounds bounds;
    unsigned short end;
} MeSatNode;

typedef struct {
    unsigned nodeCount, regionCount, ticket;
    MeSatBounds region[SAT_BATCH_REGIONS];
    MeSatNode node[SAT_BATCH_NODES];
    unsigned short next[SAT_BATCH_REGIONS][SAT_BATCH_NODES + 1] __attribute__((aligned(64)));
    unsigned done __attribute__((aligned(64)));
} MeSatBatch;

static inline void me_sat_candidates(MeSatBatch* batch, unsigned region)
{
    const MeSatBounds r = batch->region[region];
    unsigned short* next = batch->next[region];
    const unsigned count = batch->nodeCount;
    next[count] = count;
    for (unsigned i = count; i-- > 0;) {
        const MeSatNode* node = &batch->node[i];
        const MeSatBounds b = node->bounds;
        const unsigned end = node->end;
        const int disjoint = b.maxX < r.minX || b.minX > r.maxX || b.maxZ < r.minZ || b.minZ > r.maxZ;
        next[i] = disjoint && end > i && end <= count ? next[end] : i;
    }
}

#ifdef __cplusplus
extern "C" {
#endif
MeSatBatch* me_sat_begin(void);
int me_sat_submit(MeSatBatch* batch, int geometryChanged);
int me_sat_ready(const MeSatBatch* batch);
#ifdef __cplusplus
}
#endif

#endif
