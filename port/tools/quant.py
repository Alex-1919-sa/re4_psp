"""Palette quantiser for CLUT textures (T4 / T8), pure Python: median cut + 3 k-means rounds; entry 0 = transparent when
the texture has alpha 0 texels. Drafted by the local model (2026-11-13), reviewed; transparency fix in the lossless case."""
import time


def quantize(px, k):
    n = len(px)
    if n == 0:
        palette = [[0, 0, 0, 255] for _ in range(k)]
        return palette, []

    transparent = False
    for p in px:
        if p[3] == 0:
            transparent = True
            break

    palette = [None] * k
    idx = [0] * n

    if transparent:
        palette[0] = [0, 0, 0, 0]
        for i, p in enumerate(px):
            if p[3] == 0:
                idx[i] = 0

    # Collect opaque pixels
    opaque_indices = []
    for i, p in enumerate(px):
        if p[3] != 0:
            opaque_indices.append(i)

    n_opaque = len(opaque_indices)
    free_entries = k - (1 if transparent else 0)

    if n_opaque == 0:
        for j in range(k):
            if palette[j] is None:
                palette[j] = [0, 0, 0, 255]
        return palette, idx

    # Build distinct colours with counts among opaque pixels
    colour_count = {}
    for i in opaque_indices:
        p = px[i]
        key = (p[0], p[1], p[2])
        colour_count[key] = colour_count.get(key, 0) + 1

    distinct_colours = list(colour_count.keys())
    n_distinct = len(distinct_colours)

    # If no more distinct opaque colours than free entries, use them exactly
    if n_distinct <= free_entries:
        b0 = 1 if transparent else 0
        for j, c in enumerate(distinct_colours):
            palette[b0 + j] = [c[0], c[1], c[2], 255]
        # Map each opaque pixel
        colour_to_idx = {c: b0 + j for j, c in enumerate(distinct_colours)}
        for i in opaque_indices:
            p = px[i]
            key = (p[0], p[1], p[2])
            idx[i] = colour_to_idx[key]
        # Fill remaining palette entries
        for j in range(k):
            if palette[j] is None:
                palette[j] = [0, 0, 0, 255]
        return palette, idx

    # Median cut on weighted distinct colours
    # Represent each colour as (r, g, b, count)
    boxes = [(c[0], c[1], c[2], colour_count[c]) for c in distinct_colours]

    def weighted_variance(box):
        # box is a list of (r,g,b,count)
        # Compute weighted variance along each channel, return max
        if len(box) == 0:
            return 0, 0
        total = sum(b[3] for b in box)
        if total == 0:
            return 0, 0
        variances = []
        for ch in range(3):
            mu = sum(b[ch] * b[3] for b in box) / total
            var = sum(b[3] * (b[ch] - mu) ** 2 for b in box) / total
            variances.append(var)
        max_var = max(variances)
        axis = variances.index(max_var)
        return max_var, axis

    # Median cut: keep splitting until we have k_free boxes
    target_boxes = min(free_entries, n_distinct)
    queue = [boxes]

    while len(queue) < target_boxes:
        # Find box with largest weighted variance
        best_box_idx = -1
        best_var = -1
        best_axis = 0
        for bi in range(len(queue)):
            v, a = weighted_variance(queue[bi])
            if v > best_var:
                best_var = v
                best_box_idx = bi
                best_axis = a
        if best_box_idx == -1:
            break
        box = queue[best_box_idx]
        if len(box) <= 1:
            break
        # Split along best_axis at weighted median
        box_sorted = sorted(box, key=lambda b: b[best_axis])
        # Find weighted median
        total_w = sum(b[3] for b in box_sorted)
        half_w = total_w / 2.0
        cum = 0
        split_pos = 0
        for pi, b in enumerate(box_sorted):
            cum += b[3]
            if cum >= half_w:
                split_pos = pi
                break
        # Ensure we actually split (left and right non-empty)
        if split_pos == 0:
            split_pos = 1
        if split_pos >= len(box_sorted):
            split_pos = len(box_sorted) - 1
        left = box_sorted[:split_pos]
        right = box_sorted[split_pos + 1:]
        if not left or not right:
            break
        queue[best_box_idx] = left
        queue.append(right)

    # Now we have up to target_boxes boxes. Use their weighted means as initial centroids
    centroids = []
    for box in queue:
        total = sum(b[3] for b in box)
        if total == 0:
            centroids.append([0, 0, 0])
            continue
        r = sum(b[0] * b[3] for b in box) / total
        g = sum(b[1] * b[3] for b in box) / total
        b_ = sum(b[2] * b[3] for b in box) / total
        centroids.append([r, g, b_])

    # If we didn't get enough boxes, pad with duplicates of existing
    while len(centroids) < target_boxes:
        centroids.append(list(centroids[0]))

    # k-means refinement, 3 rounds, weighted
    # We work on distinct colours with their counts
    # Assign each distinct colour to nearest centroid
    # Then update centroids as weighted means

    for round_ in range(3):
        # Assign
        assignments = [0] * n_distinct
        for ci, c in enumerate(distinct_colours):
            best_d = None
            best_ci = 0
            for k_i, cent in enumerate(centroids):
                dr = c[0] - cent[0]
                dg = c[1] - cent[1]
                db = c[2] - cent[2]
                d = dr * dr + dg * dg + db * db
                if best_d is None or d < best_d:
                    best_d = d
                    best_ci = k_i
            assignments[ci] = best_ci

        # Update
        new_centroids = [[0.0, 0.0, 0.0] for _ in range(target_boxes)]
        new_counts = [0] * target_boxes
        for ci, c in enumerate(distinct_colours):
            k_i = assignments[ci]
            w = colour_count[c]
            new_centroids[k_i][0] += c[0] * w
            new_centroids[k_i][1] += c[1] * w
            new_centroids[k_i][2] += c[2] * w
            new_counts[k_i] += w

        for k_i in range(target_boxes):
            if new_counts[k_i] > 0:
                new_centroids[k_i][0] /= new_counts[k_i]
                new_centroids[k_i][1] /= new_counts[k_i]
                new_centroids[k_i][2] /= new_counts[k_i]
            else:
                # Keep old centroid
                new_centroids[k_i] = list(centroids[k_i])

        centroids = new_centroids

    # Final centroids: round to integers
    final_centroids = []
    for c in centroids:
        final_centroids.append([int(round(c[0])), int(round(c[1])), int(round(c[2]))])

    # Ensure uniqueness of final centroids; if duplicates, replace with next available distinct colour
    seen = set()
    unique_centroids = []
    for c in final_centroids:
        key = (c[0], c[1], c[2])
        if key not in seen:
            seen.add(key)
            unique_centroids.append(c)

    # If we have fewer unique centroids than target_boxes, pad with distinct colours not yet used
    used_keys = set((c[0], c[1], c[2]) for c in unique_centroids)
    for c in distinct_colours:
        if len(unique_centroids) >= target_boxes:
            break
        key = (c[0], c[1], c[2])
        if key not in used_keys:
            unique_centroids.append([c[0], c[1], c[2]])
            used_keys.add(key)

    # If still not enough, pad with zeros
    while len(unique_centroids) < target_boxes:
        unique_centroids.append([0, 0, 0])

    # Map to palette starting at index (1 if transparent else 0)
    base = 1 if transparent else 0
    for k_i in range(target_boxes):
        c = unique_centroids[k_i]
        palette[base + k_i] = [c[0], c[1], c[2], 255]

    # Map each opaque pixel to nearest palette colour (squared RGB distance)
    # Use a dict cache per distinct colour
    cache = {}
    for ci, c in enumerate(distinct_colours):
        best_d = None
        best_k = 0
        for k_i in range(target_boxes):
            pc = unique_centroids[k_i]
            dr = c[0] - pc[0]
            dg = c[1] - pc[1]
            db = c[2] - pc[2]
            d = dr * dr + dg * dg + db * db
            if best_d is None or d < best_d:
                best_d = d
                best_k = k_i
        cache[c] = best_k

    for i in opaque_indices:
        p = px[i]
        key = (p[0], p[1], p[2])
        k_i = cache[key]
        idx[i] = base + k_i

    # Fill remaining palette entries with [0, 0, 0, 255]
    for j in range(k):
        if palette[j] is None:
            palette[j] = [0, 0, 0, 255]

    return palette, idx


if __name__ == "__main__":
    # Build a 128x128 test image
    W = H = 128
    px = []
    for y in range(H):
        for x in range(W):
            r = (x * 255) // W
            g = (y * 255) // H
            b = ((x + y) * 127) // W
            # A block of transparent pixels in the top-left 32x32
            if x < 32 and y < 32:
                a = 0
            else:
                a = 255
            px.append([r, g, b, a])

    # Run k=16
    t0 = time.time()
    palette16, idx16 = quantize(px, 16)
    t1 = time.time()

    # Run k=256
    palette256, idx256 = quantize(px, 256)
    t2 = time.time()

    # Assert contract
    n = len(px)
    assert len(palette16) == 16
    assert len(idx16) == n
    assert len(palette256) == 256
    assert len(idx256) == n

    # Check index range
    for i in range(n):
        assert 0 <= idx16[i] < 16
        assert 0 <= idx256[i] < 256

    # Check transparent pixels -> 0
    for i in range(n):
        if px[i][3] == 0:
            assert idx16[i] == 0, "transparent pixel should map to 0"
            assert idx256[i] == 0, "transparent pixel should map to 0"

    # Check opaque pixels never -> 0 when transparency exists
    has_transparency = any(p[3] == 0 for p in px)
    if has_transparency:
        for i in range(n):
            if px[i][3] == 255:
                assert idx16[i] != 0, "opaque pixel should not map to 0"
                assert idx256[i] != 0, "opaque pixel should not map to 0"

    # Check palette entry 0 is [0,0,0,0] when transparency exists
    if has_transparency:
        assert palette16[0] == [0, 0, 0, 0]
        assert palette256[0] == [0, 0, 0, 0]

    # Check palette entries are [r,g,b,a] with ints 0..255
    for pal in (palette16, palette256):
        for entry in pal:
            assert len(entry) == 4
            for v in entry:
                assert isinstance(v, int)
                assert 0 <= v <= 255
            # Alpha should be 0 or 255
            assert entry[3] in (0, 255)

    # Lossless case: image with 10 colours
    # Build a small image with exactly 10 distinct opaque colours
    lossless_px = []
    test_colours = [[r, g, b] for r in range(0, 256, 26) for g in range(0, 256, 26) for b in range(0, 256, 26)]
    # Take first 10 colours
    test_colours = test_colours[:10]
    for i in range(100):
        c = test_colours[i % 10]
        lossless_px.append([c[0], c[1], c[2], 255])

    pal_lossless, idx_lossless = quantize(lossless_px, 16)
    # All pixels should map to their exact colour
    for i in range(100):
        p = lossless_px[i]
        pi = idx_lossless[i]
        assert pal_lossless[pi] == p, "lossless case should be exact"

    # Compute mean squared RGB error for k=16 and k=256
    def mse_error(px, palette, idx):
        total = 0
        count = 0
        for i, p in enumerate(px):
            if p[3] == 0:
                continue
            pi = idx[i]
            pal = palette[pi]
            dr = p[0] - pal[0]
            dg = p[1] - pal[1]
            db = p[2] - pal[2]
            total += dr * dr + dg * dg + db * db
            count += 1
        if count == 0:
            return 0.0
        return total / (count * 3)

    mse16 = mse_error(px, palette16, idx16)
    mse256 = mse_error(px, palette256, idx256)

    print("MSE (k=16):  %.4f" % mse16)
    print("MSE (k=256): %.4f" % mse256)
    print("Time (k=16):  %.4f s" % (t1 - t0))
    print("Time (k=256): %.4f s" % (t2 - t1))

    # Verify performance requirement: 16384 pixels, k=16 in under 2 seconds
    # The test image is 128x128 = 16384 pixels
    assert (t1 - t0) < 2.0, "k=16 quantization must finish in under 2 seconds"

    print("ok")
