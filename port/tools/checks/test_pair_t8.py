"""texconv.quant_rgba / pair_t8: exact palette at <= 256 colours, alpha 0 vs > 0 never mixed, level sizes."""
import os, random, sys, unittest
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import numpy as np
import texconv


class PairT8(unittest.TestCase):
    def test_exact(self):
        px = np.array([[i, 255 - i, i // 2, 255 if i % 3 else 0] for i in range(200)] * 3, np.uint8)
        pal, idx = texconv.quant_rgba(px)
        self.assertTrue((pal[idx] == px).all())

    def test_alpha_class(self):
        rnd = np.random.default_rng(1)
        px = rnd.integers(0, 256, (4096, 4), dtype=np.uint8); px[::3, 3] = 0; px[1::3, 3] = 1
        pal, idx = texconv.quant_rgba(px)
        self.assertTrue(((pal[idx][:, 3] > 0) == (px[:, 3] > 0)).all())

    def test_levels(self):
        random.seed(2)
        w, h = 64, 32
        r = texconv.pair_t8(bytes(random.randrange(256) for _ in range(w * h // 2)), [random.randrange(256) for _ in range(w * h)], w, h)
        self.assertEqual((len(r[0]), r[1], len(r[2])), (1024, 3, 64 * 32 + 32 * 16 + 16 * 8))
        self.assertIsNone(texconv.pair_t8(b"", [], 8, 8))


if __name__ == "__main__":
    unittest.main()
