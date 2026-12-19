#ifndef RE4_PSP_ROUTE_BATCH_H
#define RE4_PSP_ROUTE_BATCH_H

enum { ROUTE_BATCH_POINTS = 128, ROUTE_BATCH_QUERIES = 24, ROUTE_SHORTLIST = 10 };

typedef struct {
    float x, y, z;
} MeRoutePoint;

typedef struct {
    unsigned pointCount, queryCount, ticket;
    MeRoutePoint points[ROUTE_BATCH_POINTS];
    MeRoutePoint queries[ROUTE_BATCH_QUERIES];
    unsigned char result[ROUTE_BATCH_QUERIES][ROUTE_SHORTLIST] __attribute__((aligned(64)));
    unsigned done __attribute__((aligned(64)));
} MeRouteBatch;

// The walk tests visibility in this order. A later point wins an exact tie.
static inline void me_route_rank(const MeRoutePoint* points, unsigned pointCount,
                                 const MeRoutePoint* query, unsigned char* result)
{
    float distance[ROUTE_SHORTLIST];
    for (unsigned i = 0; i < ROUTE_SHORTLIST; ++i) {
        distance[i] = 1.0e16f;
        result[i] = 255;
    }
    const unsigned limit = pointCount < ROUTE_SHORTLIST ? pointCount : ROUTE_SHORTLIST;
    for (unsigned i = 0; i < pointCount; ++i) {
        const float dx = query->x - points[i].x;
        const float dy = query->y - points[i].y;
        const float dz = query->z - points[i].z;
        const float d = (dx * dx + dy * dy) + dz * dz;
        unsigned j = limit;
        while (j && !(d > distance[j - 1])) {
            --j;
        }
        if (j == limit) {
            continue;
        }
        for (unsigned k = limit - 1; k > j; --k) {
            distance[k] = distance[k - 1];
            result[k] = result[k - 1];
        }
        distance[j] = d;
        result[j] = i;
    }
}

#ifdef __cplusplus
extern "C" {
#endif
MeRouteBatch* me_route_begin(void);
int me_route_submit(MeRouteBatch* batch);
int me_route_ready(const MeRouteBatch* batch);
#ifdef __cplusplus
}
#endif

#endif
