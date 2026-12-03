# PS2 (SLUS-21134, USA) assets as a source for the PSP port: survey

Date 2026-11-20. Formats and numbers only, no game data. Probes: `build/ps2/tools/` (list at the end). Extracted: ISO root files and
`DATA/BIO4DAT.AFS` (1.5 GB) in `build/ps2/iso/`; BIO4MOV.AFS / BIO4MOV2.AFS only sampled (headers).
"Verified" = decoded and cross-checked against the GC data of the same object. "Inferred" = structure guessed from patterns, not cross-checked.
The decomp (`decomp/tools/motion/README.md`, `archive.py`, `fcv.py`) already documents the AFS and the PS2 containers; this survey adds models, textures,
sound, movies, rooms. Do not duplicate its tooling: `archive.py` reads the AFS, `fcv.py` reads PS2 FCV/SEQ unchanged.

## 1. Summary

| Asset class | PS2 format | GC format | Quality delta (PS2 vs GC) | PSP fit | Effort | Confidence |
|---|---|---|---|---|---|---|
| Container / disc | ISO9660 + 3 AFS (BIO4DAT 1.54 GB, 2628 named entries); `.dat` = same container as GC body, little-endian, uncompressed | FST + hakase 1 KB header + yz2 room bodies, big-endian | none; PS2 is easier (no yz2, no endian swap) | trivial | S | verified |
| Room models (SMD) | LE container; SMD header like GC; models = pre-expanded VIF/GIF strip batches | BE GX display lists with shared index arrays | r100 (+4 blocks): 58.3k tris vs 62.0k GC (-6 %); 220 models vs 86 (finer split); 4.27 MB vs 1.73 MB | positions/normals/UV already 16-bit; strips with ADC flags -> PSP strips; no colour array | M | verified (counts) |
| Character / enemy / weapon models | same BIN tag, new layout (VIF batches, palette per batch) | BIN v0x20030818, GX lists + shared arrays + weight table | rigid parts identical triangle counts; skinned bodies often 30-60 % fewer tris (Leon body 1798 vs 2519; Ganado body 610 vs 1460); some exact (Ganado 392: 1068 = 1068) | 16-bit pos/nrm/uv fits GE; weights <= 3 bones fits 8-weight GE palette | M-L | verified geometry, header partly inferred |
| Skinning | per-batch palette of <= ~15 blends of <= 3 bones (float weights), bone slot list in part header | global weight palette (u8 id[3], num, wht%) | same model: 3 bones max, same blend semantic | batches of <= 44 verts with their own <= 12-15 palette entries: maps onto GE 8-matrix palette only after re-splitting | M | partly inferred |
| Skeleton / heads | same 16-byte head records (parts_no, parent, x2, x3, pos) at +0x50; blend table (dst,a,c,pct) same | same | identical (119 heads Leon both) | direct | S | verified |
| Animation | FCV/SEQ same layout, LE | BE | 65 of 66 Leon motions identical header; 439,552 B vs 440,192 B | already handled by the port (byte swap only) | S | verified (decomp: 18683/18684 round trip) |
| Textures | custom TPL: 0x30-byte entries with GS TEX0; PSMT4 / PSMT8 linear (not GS-swizzled), CLUT RGBA8888 CSM1-swizzled, alpha 0..0x80 | GX TPL; CMPR 4 bpp (mostly), I4, IA8 | matched same-size textures: PSNR 34-41 dB vs GC (alpha masks 26 dB); 16/256 colours vs CMPR; Leon TPL 169 KB vs 212 KB | 4/8-bit CLUT maps 1:1 onto PSP CLUT4/CLUT8; only CLUT swizzle + alpha x2 + PSP swizzle needed | S | verified |
| SFX / voice | `.snd` = hakase wrapper with type 1 block (28-byte tone records) + type 2 PCM = PS-ADPCM (VAG frames, flags 0/1/7), 5444/5444 frames valid | DSP-ADPCM nests in `.das/.drs` | r100 room bank: 87 KB PCM vs 939 KB (GC); rate not decoded | SAS plays VAG natively: no re-encode; block tables need a parser | M | PCM verified, tables not decoded |
| Music / ambience | 214 ADX, all stereo 48 kHz, 432 kbps, 346 MB (in BIO4DAT.AFS) | `bgm/*.sbb` DSP-ADPCM 139 MB (we convert to AT3) | ADX 4-bit: same class of quality; no reverb tables | needs ADX decode -> ATRAC3 (same as today's pipeline, new decoder) | M | header verified |
| Movies | `.sfd` MPEG-1 512x336 29.97 fps ~3.2 Mbit/s (+ADX), 129 in BIO4MOV.AFS (1.96 GB) + BIO4MOV2.AFS (0.91 GB) | `.sfd` same codec/size, 7 files, 154 MB | same codec; PS2 has many more (event FMV, inferred) | same ffmpeg -> H.264/AT3 path (`avconv.py`) | S (per file) | verified (seq header) |
| Room logic data (CAM, SAT, ETM, EAT, AEV, RTP, FSE, ESE, BLK, ITM, STB, MDT, CNS, EMI) | same tags, same layouts, little-endian | BE | sizes within +/-10 %; LIT (lights) 15 KB vs 91 KB; EFF 76 KB vs 485 KB; MDT 15.6 KB vs 8.5 KB | direct (same as GC after swap) except LIT, EFF | S / L (EFF, LIT) | verified for structure by header compare; content not diffed |
| Executable | MIPS ELF, 3.1 MB, symbol name strings (7.7k mangled names, 1275-entry export table), no .symtab | PPC DOL (+REL) | n/a | reference only | S | verified |

Verdict preview: textures, animation, logic data, movies, containers can be swapped independently and cheaply. Models are the only
expensive part and are coupled to skeleton, skin and animation. See section 3.

## 2. Details

### 2.1 Disc and containers

- ISO9660 root: `SLUS_211.34` (3,096,892), `MODULES.DAT`, `IOPRP.IMG`, `SYSTEM.CNF`, `DATA/{BIO4DAT.AFS 1,537,845,248; BIO4MOV.AFS 1,963,034,624; BIO4MOV2.AFS 909,705,216; 0FLIST.DIR}`.
- AFS (`BIO4DAT.AFS`): `"AFS\0"`, u32 count (2628), `{u32 ofs, u32 size}[count]`, then `{u32 name_ofs, u32 name_size}` after the table, name table `{char name[0x20]; u16 date[6]; u32 size}` (0x30 each). Names repeat (language sets) and 148 entries are `size0.dat` placeholders (size 0); several `x.dat`/`x.dat` pairs exist (second with size 0). Always address by index.
- Counts (BIO4DAT): .dat 965, .adx 214, .snd 358, .rel 207, .bin 252, .tpl 564, .fnt 20, .esl 32, .eff 4, .ico 3, .hed 3.
- BIO4MOV.AFS entry 0 = `movinfo.dat` (text: per scene list of `evd\*.evd`, `Font\*.fnt`, `movie\*.sfd`, `Bgm\*.adx`): 129 sfd, 121 evd, 232 fnt, 28 adx names, i.e. the event/cutscene stream set. (Inferred: PS2 cutscenes are FMV.)
- `.dat` files: no hakase 1 KB header, no yz2: the file IS the container body: `u32 count, u32 rel(0), 0, 0; u32 ofs[count]; char tag[count][4]` (identical to `conv.body`, little-endian). r100.dat: 49 entries; GC r100 body: 51. Tags identical (CAM SAT LIT SMD SMX EFF TEX ITM ETM ETS EAR SAR EAT AEV RTP MDT CNS STB FSE ESE OSD BLK BIN TPL DRA ITA DSE EMI FCV). PS2 has one SMD (283 works) where GC has two (13 + 18) and no SHD tag.
- `.snd` (358): same hakase wrapper as GC (`cab6be20` x8 at 0, 32-byte records from 0x20, type 1 = block, type 2 = PCM, 0xFFFFFFFF end; payload at 0x400 + ofs). GC keeps sound inside the `.das/.drs` as TRANS_NEST type 4; PS2 splits it into separate `.snd`.
- `.rel` (207): per-character/enemy/weapon code modules (MIPS, sized 31 KB - 676 KB, `SNR2` magic in header). Not useful for the PSP.
- Char files: `pl00.dat`, `em10.dat`, `wepNN.dat` have the same entry count as the GC `.drs`: pl00 133 = 133, em10 698 = 698, same tag sequence per index. This makes index-wise swapping possible (GC entry i <-> PS2 entry i).
- Known oddity: `r100_01.dat` is NOT converted (big-endian GC-style SMD header, 551,936 B vs GC 530,208, 102 vs 99 works). Only one such file among the room blocks found; the decomp notes a second unconverted motion (`2433_r229:27`). Treat per file; check endianness per entry (the container itself is LE).

### 2.2 Model BIN (PS2 layout, decoded)

Little-endian. Header (u32 words):

| off | field | evidence |
|---|---|---|
| 0x00 | u8 0x30 (unknown, constant), u8 0, u16 nTex | Leon 8, matches GC nTex |
| 0x04 | pHead = 0x50 (GC "x8" also 0x50) | heads start here |
| 0x08 | u8 shift, u8 nHeads, u8 nParts(display parts), u8 0 | shift 4 / 7 / 9 verified against GC (positions = s16 / (1<<shift), identical to GC to 0.1 mm) |
| 0x0C | pParts (part records) | |
| 0x18 | version 0x20030818 (characters) / 0x20010801 (room models) | same constants as GC |
| 0x1C | pBlend (blend table, same `{s32 count; {u16 dst,a,c,pct}[]}` as GC), 0 if none | Leon: 7 entries, 50 % |
| 0x24 | flags (same bits as GC: 0xA0000300 etc.) | |
| 0x34 | f32 centre xyz + 1.0; 0x40 f32 half-extent xyz (bounding box) | |
| 0x50 | `Head[nHeads]` 16 bytes: u8 parts_no, parent (0xFF root), x2, x3, f32 x,y,z (the x f32 has junk low bits) | 119 heads for Leon both platforms |

Part record (16 bytes, at pParts): `u8 flags, u8 tex, u8 bump, u8 alpha(0xFF none), ..., u32 ofs` (ofs of the part's VIF stream, relative to the BIN). flags/tex match the GC ModelPart for the same part (Leon: PS2 part1 flags 3 tex 3 = GC part1). GC has 14 parts for Leon, PS2 7 (parts are merged per material; strips are not split per palette set).

Part stream: part header (0x10 bytes, 0x20 when more bones: first u16 = qword count of the part, then the list of **bone/part indices** the part's matrices come from, one byte each, e.g. `02 05 01 11 03 0b 06 0c`), then a DMA chain of "cnt" tags (16 bytes: u32 qwc|id<<28, u32 addr, VIFcode, VIFcode), each batch =

1. `STCYCL 4,4` + `UNPACK V4-32 addr 0x000, n qwords` (22-30 qwords): **weight palette**: pairs of qwords `{u32 slotA, slotB, slotC, count}` + `{f32 w0, w1, w2, 12}`; slot = bone-matrix slot * 4 (index in the part's bone list). 11-15 palette entries per batch. Example entries: (slots 0,4; 0.75/0.25), (8; 1.0), (8; 0.4/0.6), 3-bone (0.70, 0.13, 0.12). Rigid batches have no such block.
2. `UNPACK V4-32 addr 0x020, 1 qword`: a GIF tag: NLOOP = vertices (<= 44), EOP=1, PRE=1, PRIM = triangle strip (0x5c: strip, Gouraud, texture on, alpha blend on), NREG 3, REGS = ST, RGBAQ, XYZ2 (0x512).
3. `UNPACK V4-16 (signed) addr 0x021, 3 * nverts` elements: per vertex three V4-16 vectors:
   - V0 `s16 x,y,z, w`: position, fixed point with the model shift (value >> shift = mm); w = 2 * palette index (+ flags) for skinned batches.
   - V1 `s16 nx,ny,nz, adc`: normal, range +/-127 (divide by 127); w = ADC flag (1 = "start of a new strip: do not draw").
   - V2 `s16 s,t, 1, flag`: UV 8.8 fixed (same as GC frac 8); w in {0, 1, -1} (winding parity). Third lane is constant 1 (Q).
4. `MSCNT` (VIFcode 0x17) ends the batch.

Triangle count of a batch = (vertices with V1.w == 0) - 2. This reproduces the GC counts exactly for every rigid object checked (Leon items: 106, 204, 246, 100, 44, 112, 28, 105, 5; Ganado 41, 379, 1068), which validates the decode.

No vertex colours. Lighting is done by the VU1 microprogram (not in the data; `MODULES.DAT` / ELF contain it), so any PSP port would use GE lighting with normals (same as the current GC path: vertex colour is already unused by the game, flags bit 30 never set).

Vertex precision summary: pos s16 (shift 4-9), normal s16 (+/-127, effectively s8), UV s16 (8.8), skin index = palette slot. This maps onto GE `GU_VERTEX_16BIT | GU_NORMAL_16BIT | GU_TEXTURE_16BIT` (or 8 bit normals) with no precision loss. Vertices are NOT shared (3 x 8 = 24 bytes each, strips repeat seam vertices): r100 + blocks 102,736 batch vertices for 58.3k tris vs GC 103k list entries (but GC indexes into ~18k distinct vertices): PS2 model data 4.27 MB vs GC 1.73 MB.

#### Polygon and LOD comparison (same GC index)

| Object | PS2 tris | GC tris | PS2 batches | GC parts |
|---|---|---|---|---|
| pl00[10] item | 5 | 5 | 1 | 1 |
| pl00[12] | 28 | 28 | 1 | 1 |
| pl00[102] | 106 | 106 | 4 | 1 |
| pl00[114] | 851 | 931 | 28 | 6 |
| pl00[0] Leon body | 1798 | 2519 | 64 (7 parts) | 14 |
| pl00[2] | 466 | 958 | 17 | 6 |
| pl00[8] | 1736 | 2660 | 59 | 23 |
| em10[392] Ganado | 1068 | 1068 | 39 | 10 |
| em10[440] Ganado body | 610 | 1460 | 23 | 5 |
| em10[442] | 435 | 1119 | 16 | 5 |
| em10[256] | 379 | 379 | 14 | 4 |

Skinned characters are lighter on PS2 in about half of the compared models (not a decode artefact for the rigid ones). Triangle count of the skinned ones should be re-verified by rasterising (not done).

LODs: `emXXlow.dat` exist on PS2 as on GC (em13low, em15low, em16low, em1Clow, em1Dlow, em20low ...).

Rooms: SMD header `u8 ver(0x40), u8 flag, u16 nModel, u32 ofsBin, ofsTpl, ofsMot`; native PS2 work records 0x40 bytes (GC 0x48): 3 Vec16 (pos, rot, scale) + ids (`u8 bin, tex, mot, work`) + flags; BIN table of u32 offsets (relative to the table) then models (version 0x20010801, no palette block, rigid VIF batches), TPL table, FCV table. r100: 283 works, 148 BIN entries, 55 textures in one TPL (640 KB, mostly 4-bit 128x128 / 128x64 / 256x256, 4 8-bit).

### 2.3 Textures

PS2 TPL ("pl010a.tpl" etc.), little-endian:

```
0x00 u32 0x1000 (magic/hdr), u32 count, u32 0x10 (first entry), u32 0
entry (0x30 bytes) at 0x10 + 0x30*i:
  +0x00 u16 width, u16 height
  +0x04 u32 flags (8 = 4 bpp, 9 = 8 bpp; +0x10000 on some)   +0x08 u32 pixel qwords/CLUT size hints (0x20..0x80)  +0x0C u32 (0x40..0x800)
  +0x20 u32 ofs of pixels (from TPL start)   +0x24 u32 ofs of CLUT (= end of pixels)
  +0x28 u64 GS TEX0 (PSM bits 20-25: 0x13 PSMT8, 0x14 PSMT4; TW/TH/TBW consistent with width/height)
data: pixels linear row-major (NOT GS block swizzled), 4-bit low nibble first;
CLUT: RGBA8888, 256 entries (1 KB) for 8-bit, 32 entries (0x80) for 4-bit, in CSM1 order (index bits 3 and 4 swapped: entries 8-15 and 16-23 exchanged),
alpha 0..0x80 (0x7F typical) -> x2 for 8-bit alpha.
```

Verified by decoding Leon's `pl010a.tpl` (15 textures) to RGBA and comparing with the GC TPL (17 textures, same art):

| tex | PS2 | GC | PSNR vs GC |
|---|---|---|---|
| 0 | 32x32 8-bit, 237 colours | CMPR | 39.8 dB |
| 3 | 256x32 4-bit | CMPR | 36.9 |
| 5 | 128x128 4-bit | CMPR | 39.9 |
| 7 | 128x128 8-bit | CMPR | 37.6 |
| 6 | 64x64 4-bit | IA8 | 40.9 |
| 1, 8 | 4-bit alpha masks | I4 | 33.5, 26.3 |

Sizes: PS2 textures are always <= 256 (no 512/640 source images seen here), no mip levels stored (GC also single level in these). GC format mix for pl00: 21 CMPR / 5 IA8 / 3 I4; PS2: 23 CLUT4 / 4 CLUT8. pl00 TPL total 169 KB vs 212 KB. Some textures differ in size/orientation vs the GC one at the same index (tex 2: 256x128 vs 128x256): index pairing is not guaranteed inside a TPL (15 vs 17 entries); the model's own `tex` ids point into the PS2 TPL, so models and textures from the same platform must stay together.

PSP fit: write the 4/8-bit indices as GE CLUT4/CLUT8 (index order, the PSP wants the usual swizzle; CLUT in 8888 with alpha x2 clamp, entries in the CSM1-unswizzled order). Because palettes cap at 16/256 colours, there is no resampling cost and half the PSP memory of RGBA; this matches what `texconv.cmpr_t4` already produces (T4) but from the source palette instead of a requantised one. Textures for several objects (hair alphas) look correct after decode (visually checked on a contact sheet of Leon). For PS2 conversion, transient GC TPL entries remain valid CMPR; `conv.tpl` uses a side registry for native T4 only when the exact CMPR payload survives unchanged. Resized or disabled paths therefore retain a valid CMPR source instead of interpreting PSP-swizzled T4 bytes as CMPR.

### 2.4 Skeleton and animation

- Skeleton: PS2 BIN heads identical in format to GC (see 2.2). Leon 119 heads both. The PS2 Ada skeleton adds parts 90-97 (decomp).
- FCV: u16 maxFrame (& 0x3FFF), u8 nJoints, u16 kind[], u8 partsNo[], keys f32/s16/s8 values and tangents (Hermite), 30 fps, same as GC, LE. pl00 FCV entries 66 vs 66; 65 match (maxFrame, nJoints); one has 27 vs 28 joints. Bytes 439,552 vs 440,192 (-0.15 %). SEQ tables same. Face/shape animation: PS2 head models had no shape table seen in the two models checked (em10[440] part 1 is an ordinary VIF part with a longer bone list); morph targets not located (risk).

### 2.5 Sound

- SFX: `.snd` type 2 payload is PS-ADPCM: every 16-byte frame has predictor/shift byte (<= 4, <= 12) and flag byte in {0, 1, 7}; r100.snd: 5444 of 5444 frames valid, 39 end frames (flag 1) and 39 loop-end frames (flag 7). Type 1 block = records of 28 bytes (`u32 id, u8 adsr bytes `144023ff 00ff38ff`, ...`); layout not decoded (sample rate, loop points are in these records; pitch/ADSR as SPU2 registers). PSP SAS plays VAG natively; no re-encoding, unlike our GC DSP-ADPCM -> VAG conversion.
- r100 room bank: PCM 0x15440 = 87,104 B (PS2) vs 0x776b8 + 0x6dcfb = 938,931 B (GC): PS2 banks are ~10x smaller (lower rates or fewer/shorter samples; rate not decoded).
- Voice/streams: `st*.adx`, 214 files, all CRI ADX, version 4, 4-bit, 18-byte blocks, stereo, 48 kHz, 432 kbps, total 346 MB (st000 8.6 s ... st001 131.9 s). GC bgm is `bgm/bio4bgm.sbb` DSP-ADPCM (139 MB). PSP: ADX must be decoded offline and encoded to ATRAC3 (the pipeline for GC already does this from DSP-ADPCM). ADX is simple (fixed predictor, 32 samples per block) so the decoder is ~60 lines; loop points are in the ADX header (not read).

### 2.6 Movies

- `.sfd` (Sofdec) in BIO4MOV.AFS: MPEG-PS, MPEG-1 video 512x336, frame rate code 4 (29.97), ~3.21 Mbit/s, stream ids 0xE0 video / 0xC0 audio (ADX). Same codec and size as the GC `.sfd` (7 files, 154 MB). `avconv.py` works unchanged on them (ffmpeg demuxes). PS2 total 2.87 GB / 129 files; most are likely event FMV that GC renders in real time.

### 2.7 Room logic data

Same tags and same internal layouts, little-endian, i.e. GC converter swap tables apply to PS2 bytes in reverse (they don't need swapping on a little-endian PSP). Header compare (r100): CAM ('B404'...), SAT (same first words 0x800277f8), AEV/FSE/ESE/BLK/ITA ('AEV', 'FSE', 'ESE', 'BLK' magic), RTP ('RTP2' 0x42 count), ETM (`u32 0xf` count), CNS, MDT (6 languages; PS2 block 15.6 KB vs 8.5 KB), STB, EMI identical structure. Different content: LIT 15,392 vs 90,944 B, EFF 75,744 vs 485,344 B (effects scripts/tables differ in count: first offsets 0x30/0x60 vs 0x40/0xA0). Content not diffed (the AEV/EAT tables of the PS2 room differ: different enemy lists are plausible, since SAT/EAT sizes differ a few %). Sizes: PS2 SAT 167,168 vs GC 171,232; EAT 212,128 vs 216,864; ETM 173,664 vs 267,360.

Game code assumption: the GC-decomp game code reads these through the same container slots (GetDataExt by tag), so PS2 data cannot be mixed within one room at the entry level unless the content is consistent (collision SAT vs models; enemy lists vs EAT; LIT vs lighting).

### 2.8 Executable

`SLUS_211.34`: MIPS ELF (e_machine 8, entry 0x100008), 107 sections: `.text` 2.03 MB @0x100000, `.data` 454 KB, `.sndata`, `.bss` 879 KB, 100 `.DVP.overlay.*` sections (2 KB overlay chunks for VU code). No `.symtab`/`.debug`. But the file embeds linker-name strings: ~7.7k mangled C++ names (`YarareInitCube__FP3cEmffffffsUs`, `endEvent__8cSubCharUi`, `_GLOBAL_$I$D__ps2_Bio4_Prog_cam_ctrl.cpp` = source file names) and a 12-byte table `{u32 aux, u32 name_va, u32 addr}` at file offset 0x283EE4 (1275 entries, vaddr = file offset + 0xFF000) used for REL module linking. These match the decomp's PS2 type/function names (`tools/ps2sym.py` uses the debug-build ELF `SLPS_000.00`, which has full debug info; the USA disc ELF is the retail one). Useful to locate PS2 loaders by name, not by address (only 1275 addresses).

## 3. Asset-swap assessment

Independent swaps (no game-code change, our offline pipeline only):

1. Containers: read PS2 `.dat` instead of GC `.das/.drs`: simpler (no yz2, no hakase). But the per-file data must be consistent within one file.
2. Textures alone: only if the model's texture ids still point to the right PS2 texture. The TPL index sets differ (15 vs 17), so textures of a model must come with the PS2 model, or the GC textures stay. Palette textures can be injected into our current sidecar path (CLUT4/8), but only for GC models whose TPL is replaced entirely and whose UVs are the same: UV layouts are shared for rigid objects (verified UV 8.8 identical for items), unverified for characters.
3. Sound effects alone (`.snd`, SAS VAG): the game code refers to sound IDs from the SE tables in the same banks; PS2 banks have different sample sets (10x smaller bank in r100). A swap is safe only with the matching PS2 table plus PS2 sound-table-driven code, which is the SPU2 bank format, not the GC ISS format the game code parses. Medium risk; the PS2 block format would need a converter to our GC-shaped `.idx` records.
4. Music (ADX -> ATRAC3): independent, but cue numbering (`bgmtbl.dat`, st000...) differs from GC `bio4bgm.sbb`; game code references by BGM number, PS2 has `bgmtbl.dat` (11,648 bytes) and `.hed`.
5. Movies: independent.
6. Animation: PS2 FCV are the same as GC (swap only); nothing to gain.

Coupled: model + skeleton + weight table + animation + texture set (+ the .rel code in PS2 which we don't use). A PS2 BIN can replace a GC BIN at the same container index if the converter emits the PSP sidecar from PS2 batches AND the game's CPU skinning/`blendTbl`/`flipTbl` assumptions hold: the current GC data path uses vtxOrig/nrmOrig arrays (`conv.model_bin` swaps GX display lists; `gx.c` reads indexed arrays natively; the CPU skins `nVtx` vertices through `MakeWeightPalette`). PS2 BINs have no `vtx`/`nrm`/weights arrays (header fields at 0x2C-0x3A do not exist), so the game's CPU skin and shape code (`CalcSk1_x`, `CalculateShape_new`) and `cModel` setup read fields that are garbage/absent. The offline converter has to synthesise the full GC-shaped ModelData (unique vertex array by (pos, matrix idx), normal array, weight table from the batch palettes, GX-like display lists (or skip them and use the sidecar only)) from PS2 batches. That is feasible offline (weights <= 3 bones, per-vertex palette index maps to unique weight entries; strip -> list expansion is trivial) and would keep the game code unchanged, but the shape/morph tables (face), `blendTbl`, `flip` and per-part `x2/x3` head fields must be carried across, and models where GC has materially more triangles (Ganado heads/bodies, Leon) would change look and LOD budgets.

Offline converter PS2 -> existing PSP sidecar: workable for rigid models (items, weapons, room scenery) with moderate effort; for skinned models it needs the synthetic ModelData described above. No game-code change is required for rooms/items as long as the TPL/`tex` ids come from the same file. Scenery models are separated into more, smaller models with 3x vertex data; the PSP sidecar path (unindexed streams) already uses non-shared vertices, so memory for room models doubles vs GC only if we keep both.

## 4. Risks and unknowns

- Skinned triangle counts differ per model class (-30 to -60 % on several); needs rasterised check that nothing is missing (some GC models are also double-sided/duplicated).
- Weight palette: slot encoding (`slot*4`) and the full part header (first u16, what 0x30 means at +0) are inferred, not proven. Face morph targets/shape table not found on PS2.
- ADC / parity lanes (V1.w, V2.w) interpretation fits the triangle counts, but the winding rule (+/-1) is unproven; use the GC model of the same object to validate when writing the converter.
- Lighting/shading: PS2 uses VU1 lighting (not in data), alpha 0x80 range; texture alpha blending (ABE=1 in PRIM) per part not mapped to GC alphaSetup/alphaRef semantics.
- SFX block tables and sample rates not decoded; loop/ADSR in SPU2 register form.
- Room consistency: PS2 and GC rooms are different builds of the same level (LIT, EFF, ETM, SAT differ). Mixing GC collision/events with PS2 visuals is likely to show gaps. PS2 r100 appears to have 454 works vs GC 229.
- Reuse/legal: same as GC (user-owned disc). Disk: PS2 `BIO4DAT.AFS` 1.5 GB, movies 2.9 GB (not extracted).
- The PS2 retail ELF is not the debug build; `SLPS_000.00` debug symbols are what the decomp's ps2sym uses. Not available here.
- The Dreamcast port reportedly moved from GC to PS2 assets (see https://github.com/Bruceleeto/re4dc): README credits "lighter PS2 room assets", PS2 models for weapons, Leon, Ashley, enemies and animals, rooms rebuilt from PS2 data. It does not state its reasoning; the consistent explanation is the platform: lower texture/geometry budget and 16-bit/palette data, which also holds for the PSP. It keeps the GC game code and collision data.

## 5. Recommended order of work

1. Textures (S, high payoff for memory/quality): write `ps2tpl` -> CLUT4/CLUT8 GE textures; test on rigid objects and weapons first (UV identical). Compare RAM use with the CMPR/T4 path: PS2 4-bit/8-bit data is already PSP-native.
2. Rigid models: items, weapons, room scenery: PS2 batches -> existing sidecar (indexing not needed); verify triangle counts against GC (exact match achievable); measure vertex memory.
3. Movies: no work unless the cutscene set is wanted; ADX -> ATRAC3 (`st*.adx`) for streams; skip PS2-only FMV.
4. Sound: decode type 1 blocks (28-byte records) and map to the existing `.idx` form; use VAG as is.
5. Skinned characters: synthesise the full GC ModelData (vtxOrig, nrmOrig, weights, blend/flip) from PS2 batches. Evaluate LOD/poly counts (Leon, Ganado) before committing.
6. Rooms (SAT, EAT, ETM, EFF): only after models are consistent with the PS2 versions; swap whole files per room, not per tag.

## 6. Probe scripts (build/ps2/tools/)

- `afs.py` AFS reader (`Afs.get(name|index)`, list in `build/ps2/afs_list.txt`).
- `cont.py` container parser (LE/BE).
- `ps2model.py` model BIN header, parts, VIF batch walker, triangle counter.
- `cmp_models.py` PS2 vs GC model statistics (`pl00.dat em/pl00.drs 0x400`).
- `gcmodel.py` GC display-list triangle counter (lenient, for rooms).
- `room_stats.py` room SMD totals; `tpl2.py` PS2/GC TPL entries and RGBA decode; `montage.py`, `png.py`, `cmp_tex.py` texture sheet and PSNR.
- `vif.py` early DMA walker; `symtab.py` ELF export table reader.

## 7. PS2 rooms: design constraint (agent-perf r5, 2026-11-28; not built)

- Room code addresses SMD works by number: 34 call sites (`SmdGetWorkPtr(0x22)` in r320, r332 ...; scroll.cpp registers a
  cObj per used work by id). The PS2 SMD has a different work count (r100: 283 vs GC 229), 0x40-byte records (GC 0x48) and
  `r100_01` is big-endian. A whole-SMD swap breaks those references and the GC collision / event data that stays.
- Design that keeps the GC data: keep the GC SMD work table and GC BIN headers (bbox, skeleton for animated works); map each
  GC work to the PS2 work(s) with the same transform (pos / rot / scale Vec16) and bbox; emit the PS2 VIF batches of those
  works as the GE sidecar lists under the GC BIN's keys (gemodel k1/k2), textures from the PS2 TPL (PSMT4/8 -> T4/T8 direct).
  Then per work: triangle coverage PS2 vs GC (doc 2.2 counter), billboards / far lists / PVS rebaked from the PS2 meshes,
  lm.py vs Dolphin room by room (r100-r103 first).
- Open: PS2 splits one GC model into several (r100: 220 vs 86 models); several PS2 works per GC work need one merged sidecar
  entry. Animated works (FCV table per SMD) must keep the GC part layout or be excluded.

### Placement inventory from the source discs

In the main PS2 r100 SMD the BIN table begins at 0x46D0, exactly 0x10 + 283 × 0x40.
The three vectors occupy 16 bytes each, with model/texture/motion/work IDs at +0x30.
The r100_01 container is little-endian but its embedded SMD uses the big-endian GC
layout. Its BIN table starts at 0x1CE0, exactly 0x10 + 102 × 0x48.

Run `port/tools/room_work_matches.py IMAGE r100 r101 r102 r103` to count numbered
placements with a non-null model entry, texture ID and no motion ID, including room blocks. One-to-one
exact transform matches are candidates for a mesh and material comparison. Counts
include all eligible records regardless of whether their group is currently visible.

| Room | GC records | PS2 records | Unique transform on both sides | Ambiguous GC records | Unmatched GC records |
|---|---:|---:|---:|---:|---:|
| r100 | 324 | 556 | 16 | 202 | 106 |
| r101 | 209 | 209 | 17 | 25 | 167 |
| r102 | 46 | 43 | 2 | 20 | 24 |
| r103 | 286 | 134 | 4 | 31 | 251 |

### Read-only r100 mesh check and staged import

The pilot diagnostic can be run against the pinned GC image and extracted PS2 AFS:

```sh
python3 port/tools/r100_ps2_pilot.py ~/Downloads/re4_g4be08/disc1.gcm
```

The SMD TPL directory contains relative offsets, not a count prefix. For matched
`SMD4/work2`, GC texture-table id 0 points to offset `0x20`, whose embedded TPL
has zero entries. PS2 texture-table id 0 points to offset `0x10`, whose embedded
TPL has 55 entries. The PS2 mesh uses texture slot 52, present as a 128×128
PSMT4 image. Its local bounds match the GC mesh exactly (`-20775..15053`,
`-482..3896`, `-10332..6633`); it has 164 triangles vs GC's 340, with the same
part count, flags, and non-texture material fields. The differing numeric texture
ids and UV ranges are platform-local: the importer keeps PS2 geometry, UVs, and
slot 52 together, so it needs no GC-to-PS2 UV remap. The measured GC UV box is
`(-1.398..2.402, -2.234..3.234)` and PS2's is `(0.492..0.836, 0.492..0.828)`.
The diagnostic reports the GC non-white vertex colour as an appearance caveat.
It is read-only and emits no asset files.

To stage the room pilot, start with a complete converted-disc clone, including
the sound `.vag`/`.idx` files and GE sidecars. A v4 GE sidecar also requires its
matching `ge.pak`. The importer reads the original GameCube GCM and the PS2
`BIO4DAT.AFS`, then uses `build/disc_snd` as the immutable converted-room
scaffold and writes into a separate clone, `build/disc_ps2room` (copy disc_snd there first). It fails
closed if the stage, baseline room/sidecar, or r100 nested sound entries are
missing. Use the converter Python environment with NumPy/SciPy available:

```sh
PYTHONPATH=port/tools /path/to/converter-python port/tools/r100_ps2_import.py \
  ~/Downloads/re4_g4be08/disc1.gcm
```

The selected placement is isolated in unused SMD4 BIN13/TPL1 slots; BIN0 and
TPL0 are shared by other works and remain unchanged. The importer converts the
PS2 geometry and embedded PS2 texture through the normal converter, remaps its
single material from texture 52 to slot 0, then transplants only the new mesh,
texture and work IDs into the converted baseline room. Other room entries and
the other SMD4 work records stay byte-identical. Keeping the baseline's
converted model records also preserves the existing GE display-list stamps and
GE-skin flags; regenerating unrelated models with a partial converter would
remove those fields and changes the hardware result. The baseline sidecar is
merged with the two new GE entries and written as a valid inline v3 sidecar,
without repacking or changing unrelated entries in `ge.pak`.

Reruns are repeatable: they always rebuild from the original GCM/PS2 assets and
the configured `--baseline`, never from the previously modified staged room.
The default baseline must remain a complete compatible converted disc. Set
`--stage` only to a separate cloned disc; the importer refuses to use the
baseline directory as its output.

Validate placement/sound preservation and the slot-52 T4 payload/CLUT with:

```sh
PYTHONPATH=port/tools /path/to/converter-python build/run/verify_ps2room30.py
```

For a PS2 character conversion, audit the model first, then convert only the
selected GC container using the model and texture replacements in the default
`build/ps2/iso/DATA/BIO4DAT.AFS`:

```sh
python3 port/tools/ps2swap.py check pl00
python3 port/tools/conv.py ~/Downloads/re4_g4be08/disc1.gcm --ps2 --only 'em/pl00.drs' --out build/disc_ps2_chars
```

This produces a selected DRS and GE sidecar in the staging directory; pl00's
known hair entries remain GC. Ensure the PS2 AFS exists at the default path.
This subset is not a complete release tree.
