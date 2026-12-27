/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Host unit + fault-injection tests for NoUMTS v1.0.0 (7/7). */
#include "noumts.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static uint64_t g_rng = 0x9E3779B97F4A7C15ULL;
static float rand_u(void)
{
	g_rng ^= g_rng << 13;
	g_rng ^= g_rng >> 7;
	g_rng ^= g_rng << 17;
	return (float)(g_rng & 0xFFFFFFu) / (float)0x1000000u;
}

static float rand_n(void)
{
	const float u1 = rand_u() + 1e-7f;
	const float u2 = rand_u();
	return sqrtf(-2.0f * logf(u1)) * cosf(2.0f * (float)M_PI * u2);
}

static const int8_t k_a16[16] = {
	1, 1, 1, 1, 1, 1, -1, -1, 1, -1, 1, -1, 1, -1, -1, 1
};
static const int8_t k_g_psc[16] = {
	1, 1, 1, -1, -1, 1, -1, -1, 1, 1, 1, -1, 1, -1, 1, 1
};
static const int8_t k_b16[16] = {
	1, 1, 1, 1, 1, 1, -1, -1, -1, 1, -1, 1, -1, 1, 1, -1
};
static const int8_t k_z_out[16] = {
	1, 1, 1, -1, 1, 1, -1, -1, 1, -1, 1, -1, -1, -1, -1, -1
};
static const uint8_t k_ssc_g[64][15] = {
	{  0, 0, 1, 7, 8, 9,14, 7, 9,15, 1, 6,14, 6,15 },
	{  0, 0, 4,15, 6, 2,13,15, 2, 9, 4,11,13,11, 9 },
};
/* Subset lookup helper using known rows for tests (G0, G13, G36, G51, G09) */
static uint8_t test_ssc_idx(uint8_t grp, uint8_t slot)
{
	static const uint8_t g9[15]  = {  0, 5,12, 1,13, 1, 5, 4, 4,12, 9, 8, 0,13, 9 };
	static const uint8_t g13[15] = {  0, 7,13, 9,13, 0,14,14, 7, 4,10, 3, 9, 4, 3 };
	static const uint8_t g36[15] = {  1, 9, 2, 1,12,15, 7, 9, 7,12,10,10,15, 2, 4 };
	static const uint8_t g51[15] = {  2,12,10, 4, 3,11, 3,10, 5, 5, 4, 2,13,12,11 };
	static const uint8_t g59[15] = {  4, 9,11, 5, 4,11, 7, 8, 6, 5, 6, 7,10,10, 8 };
	if (grp == 0u) return k_ssc_g[0][slot % 15u];
	if (grp == 9u) return g9[slot % 15u];
	if (grp == 13u) return g13[slot % 15u];
	if (grp == 36u) return g36[slot % 15u];
	if (grp == 51u) return g51[slot % 15u];
	if (grp == 59u) return g59[slot % 15u];
	return 0u;
}

static float test_ant2_sign(uint32_t fs, int sy)
{
	const uint32_t idx = (fs % 15u) * 10u + (uint32_t)sy;
	if (idx == 149u) return 1.0f;
	return (((idx >> 1) & 1u) == 0u) ? -1.0f : 1.0f;
}

static void synth_umts_sttd_tti(const noumts_ws_t *ws, uint16_t psc,
				const uint8_t bch[30][18], float amp,
				float h1r, float h1i, float h2r, float h2i,
				float out_c[][2])
{
	const uint8_t grp = (uint8_t)(psc / 8u);
	float d1r[30][9], d1i[30][9], d2r[30][9], d2i[30][9];
	for (uint32_t s = 0u; s < 30u; s++) {
		for (uint32_t k = 0u; k < 9u; k++) {
			d1r[s][k] = bch[s][2u * k] ? -1.0f : 1.0f;
			d1i[s][k] = bch[s][2u * k + 1u] ? -1.0f : 1.0f;
		}
	}
	/* TS 25.211 §5.3.3.3.1 STTD encoding (even->odd cross-slot, slot 14 last sym non-STTD) */
	for (uint32_t f = 0u; f < 2u; f++) {
		for (uint32_t sl = 0u; sl < 15u; sl++) {
			const uint32_t s = f * 15u + sl;
			const uint32_t ks = (sl & 1u) ? 1u : 0u;
			for (uint32_t k = ks; k + 1u < 9u; k += 2u) {
				d2r[s][k] = -d1r[s][k + 1u]; d2i[s][k] = d1i[s][k + 1u];
				d2r[s][k + 1u] = d1r[s][k];  d2i[s][k + 1u] = -d1i[s][k];
			}
			if ((sl & 1u) == 0u && sl < 14u) {
				d2r[s][8] = -d1r[s + 1u][0]; d2i[s][8] = d1i[s + 1u][0];
				d2r[s + 1u][0] = d1r[s][8];  d2i[s + 1u][0] = -d1i[s][8];
			} else if (sl == 14u) {
				d2r[s][8] = d1r[s][8]; d2i[s][8] = d1i[s][8];
			}
		}
	}
	for (uint32_t s = 0u; s < 30u; s++) {
		const uint32_t fs = s % 15u;
		const uint32_t base = s * NOUMTS_CHIPS_SLOT;
		const uint8_t ssc = test_ssc_idx(grp, (uint8_t)fs);
		for (int m = 0; m < 16; m++) {
			const int h = __builtin_popcount((unsigned)(ssc & m)) & 1 ? -1 : 1;
			for (int r = 0; r < 16; r++) {
				const float pv = (float)(k_g_psc[m] * k_a16[r]);
				const float sv = (float)(h * k_z_out[m] * k_b16[r]);
				const float v = amp * 0.40f * (pv + sv);
				const float xr = h1r * v - h1i * v, xi = h1r * v + h1i * v;
				out_c[base + (uint32_t)(m * 16 + r)][0] = xr;
				out_c[base + (uint32_t)(m * 16 + r)][1] = xi;
			}
		}
		noumts_gold_t gd;
		noumts_gold_init(ws, psc, fs * NOUMTS_CHIPS_SLOT, &gd);
		for (uint32_t sy = 0u; sy < 10u; sy++) {
			const float a2 = test_ant2_sign(fs, (int)sy);
			const float t1r = amp * 0.55f * 0.7071f, t1i = t1r;
			const float t2r = a2 * t1r, t2i = a2 * t1i;
			for (uint32_t c = 0u; c < 256u; c++) {
				const uint32_t idx = base + sy * 256u + c;
				float ci, cq;
				noumts_gold_chip(&gd, &ci, &cq);
				float x1r = t1r, x1i = t1i, x2r = t2r, x2i = t2i;
				if (sy >= 1u) {
					const float w = (c < 128u) ? 1.0f : -1.0f;
					const float sc = amp * 0.55f * 0.7071f * w;
					x1r += sc * d1r[s][sy - 1u]; x1i += sc * d1i[s][sy - 1u];
					x2r += sc * d2r[s][sy - 1u]; x2i += sc * d2i[s][sy - 1u];
				}
				const float s1r = x1r * ci - x1i * cq, s1i = x1r * cq + x1i * ci;
				const float s2r = x2r * ci - x2i * cq, s2i = x2r * cq + x2i * ci;
				const float yr = (h1r * s1r - h1i * s1i) + (h2r * s2r - h2i * s2i);
				const float yi = (h1r * s1i + h1i * s1r) + (h2r * s2i + h2i * s2r);
				if (sy == 0u) { out_c[idx][0] += yr; out_c[idx][1] += yi; }
				else { out_c[idx][0] = yr; out_c[idx][1] = yi; }
			}
		}
	}
}

static uint32_t pack_10b(float i_val, float q_val)
{
	int ii = (int)lrintf(i_val);
	int qq = (int)lrintf(q_val);
	if (ii > 511) ii = 511;
	if (ii < -512) ii = -512;
	if (qq > 511) qq = 511;
	if (qq < -512) qq = -512;
	return (((uint32_t)ii & 0x3FFu) << 10) | ((uint32_t)qq & 0x3FFu);
}

static void synth_umts_chips(const noumts_ws_t *ws, uint16_t psc, uint8_t slot0,
			     uint8_t n_slots, uint8_t tti_half,
			     const uint8_t bch[30][18], float amp,
			     float out_c[][2])
{
	const uint8_t grp = (uint8_t)(psc / 8u);
	for (uint32_t sl = 0u; sl < n_slots; sl++) {
		const uint32_t fs = (uint32_t)((slot0 + sl) % 15u);
		const uint32_t base = sl * NOUMTS_CHIPS_SLOT;
		const uint8_t ssc = test_ssc_idx(grp, (uint8_t)fs);
		for (int m = 0; m < 16; m++) {
			const int h = __builtin_popcount((unsigned)(ssc & m)) & 1 ? -1 : 1;
			for (int r = 0; r < 16; r++) {
				const float pv = (float)(k_g_psc[m] * k_a16[r]);
				const float sv = (float)(h * k_z_out[m] * k_b16[r]);
				const float v = amp * 0.45f * (pv + sv);
				out_c[base + (uint32_t)(m * 16 + r)][0] = v;
				out_c[base + (uint32_t)(m * 16 + r)][1] = v;
			}
		}
		noumts_gold_t gd;
		noumts_gold_init(ws, psc, fs * NOUMTS_CHIPS_SLOT, &gd);
		for (uint32_t sy = 0u; sy < 10u; sy++) {
			float bi = 1.0f, bq = 1.0f;
			if (sy >= 1u && bch) {
				const uint32_t sidx = (uint32_t)(tti_half & 1u) * 15u + fs;
				bi = bch[sidx][2u * (sy - 1u)] ? -1.0f : 1.0f;
				bq = bch[sidx][2u * (sy - 1u) + 1u] ? -1.0f : 1.0f;
			}
			for (uint32_t c = 0u; c < 256u; c++) {
				const uint32_t idx = base + sy * 256u + c;
				float ci, cq;
				noumts_gold_chip(&gd, &ci, &cq);
				float sr = amp * 0.65f * 0.7071f;
				float si = amp * 0.65f * 0.7071f;
				if (sy >= 1u && bch) {
					const float s1 = (c < 128u) ? 1.0f : -1.0f;
					sr += amp * 0.65f * 0.7071f * s1 * bi;
					si += amp * 0.65f * 0.7071f * s1 * bq;
				}
				const float yr = sr * ci - si * cq;
				const float yi = sr * cq + si * ci;
				if (sy == 0u) {
					out_c[idx][0] += yr;
					out_c[idx][1] += yi;
				} else {
					out_c[idx][0] = yr;
					out_c[idx][1] = yi;
				}
			}
		}
	}
}

static void chips_to_16m_words(const float chips[][2], int n_chips, int lead_chips,
			       float f_off_hz, float noise_std, float dc_i, float dc_q,
			       float tap2_amp, uint32_t *words, int n_words)
{
	const float ratio = NOUMTS_CHIP_RATE / NOUMTS_FS_16M;
	for (int k = 0; k < n_words; k++) {
		const float p = (float)k * ratio - (float)lead_chips;
		float cr = 0.0f, ci = 0.0f;
		const int i0 = (int)floorf(p);
		if (i0 >= 0 && i0 + 1 < n_chips) {
			const float fr = p - (float)i0;
			cr = chips[i0][0] + (chips[i0 + 1][0] - chips[i0][0]) * fr;
			ci = chips[i0][1] + (chips[i0 + 1][1] - chips[i0][1]) * fr;
		}
		if (tap2_amp != 0.0f) {
			const int j0 = i0 - 2;
			if (j0 >= 0 && j0 + 1 < n_chips) {
				cr += tap2_amp * chips[j0][0];
				ci += tap2_amp * chips[j0][1];
			}
		}
		const float ang = 2.0f * (float)M_PI * f_off_hz * (float)k / NOUMTS_FS_16M;
		const float cs = cosf(ang), sn = sinf(ang);
		const float xr = cr * cs - ci * sn + dc_i + noise_std * rand_n();
		const float xi = cr * sn + ci * cs + dc_q + noise_std * rand_n();
		words[k] = pack_10b(xr, xi);
	}
}

static void test1_codes_crc16_viterbi(noumts_ws_t *ws)
{
	/* Verify Gold LFSR jump == sequential stepping */
	uint32_t sx = 1u, sy = 0x3FFFFu;
	for (int i = 0; i < 4000; i++) {
		sx = noumts_lf_step_x(sx);
		sy = noumts_lf_step_y(sy);
	}
	assert(noumts_lf_jump(ws->mat_x, 1u, 4000u) == sx);
	assert(noumts_lf_jump(ws->mat_y, 0x3FFFFu, 4000u) == sy);

	/* Verify 16-pt FWHT matches exact Hadamard row projection */
	float br[16], bi[16], fr[16], fi[16];
	for (int m = 0; m < 16; m++) {
		br[m] = (__builtin_popcount((unsigned)(11 & m)) & 1) ? -1.0f : 1.0f;
		bi[m] = 0.0f;
	}
	noumts_ssc_fwht(br, bi, fr, fi);
	assert(fabsf(fr[11] - 16.0f) < 1e-4f);
	for (int k = 0; k < 16; k++) {
		if (k != 11) assert(fabsf(fr[k]) < 1e-4f);
	}

	/* Verify BCH CRC-16 + K=9 Viterbi roundtrip + single-bit flip rejection */
	uint8_t info[NOUMTS_BCH_BITS];
	memset(info, 0, sizeof(info));
	uint16_t sfn_in = 1342u;
	uint16_t sfnp = sfn_in >> 1;
	for (int k = 0; k < 11; k++) info[k] = (uint8_t)((sfnp >> (10 - k)) & 1u);
	info[11] = 1u; info[14] = 1u; /* payload_type = 9 */
	uint8_t sb[NOUMTS_SLOTS_TTI][18];
	noumts_bch_encode(info, sb);
	float llr[NOUMTS_SLOTS_TTI][18];
	uint8_t val[NOUMTS_SLOTS_TTI];
	for (int s = 0; s < 30; s++) {
		val[s] = 1u;
		for (int b = 0; b < 18; b++) llr[s][b] = sb[s][b] ? -2.0f : 2.0f;
	}
	uint8_t dec[NOUMTS_BCH_BITS];
	uint16_t sfn_out = 0u;
	assert(noumts_bch_decode(ws, llr, val, dec, &sfn_out) == 1);
	assert(sfn_out == sfn_in && memcmp(info, dec, NOUMTS_BCH_BITS) == 0);
	/* Reject 1-bit flipped CRC-16 via hard bit check */
	info[100] ^= 1u;
	uint16_t c1 = noumts_crc16(info, NOUMTS_BCH_BITS);
	info[100] ^= 1u;
	assert(c1 != noumts_crc16(info, NOUMTS_BCH_BITS));
	printf("[TEST 1] codes_gold_hadamard_crc16_viterbi: jump+FWHT+K9+CRC16 OK\n");
}

static void test2_cold_cfo_multipath_16m(noumts_ws_t *ws)
{
	static float chips[5 * NOUMTS_CHIPS_SLOT][2];
	static uint32_t words[46080];
	memset(chips, 0, sizeof(chips));
	synth_umts_chips(ws, 291u, 4u, 5u, 0u, NULL, 90.0f, chips); /* G36, PSC=291 */
	chips_to_16m_words(chips, 5 * NOUMTS_CHIPS_SLOT, 320, -12900.0f, 38.0f, 120.0f, -80.0f, 0.35f, words, 46080);
	noumts_scan_out_t out;
	int rc = noumts_scan_16m(ws, words, 46080, 1958400u, 9792u, 0.0f, 0.0f, &out);
	assert(rc == 1 && out.n_cells == 1u);
	assert(out.cells[0].psc == 291u && out.cells[0].code_group == 36u && out.cells[0].slot_idx == 4u);
	assert(fabsf(out.cells[0].cfo_hz - (-12900.0f)) < 2500.0f);
	printf("[TEST 2] psch_ssch_cpich_cold_cfo_16m: PSC=%u G=%u s0=%u cfo=%.0fHz psch=%.1fdB cpich=%.1fdB OK\n",
	       (unsigned)out.cells[0].psc, (unsigned)out.cells[0].code_group,
	       (unsigned)out.cells[0].slot_idx, (double)out.cells[0].cfo_hz,
	       (double)out.cells[0].psch_snr_db, (double)out.cells[0].cpich_snr_db);
}

static void test3_offset_channel_16m(noumts_ws_t *ws)
{
	static float chips[5 * NOUMTS_CHIPS_SLOT][2];
	static uint32_t words[46080];
	memset(chips, 0, sizeof(chips));
	synth_umts_chips(ws, 104u, 7u, 5u, 0u, NULL, 95.0f, chips); /* G13, PSC=104 */
	chips_to_16m_words(chips, 5 * NOUMTS_CHIPS_SLOT, 610, 2500000.0f + 5400.0f, 30.0f, 40.0f, -30.0f, 0.25f, words, 46080);
	noumts_scan_out_t out;
	int rc = noumts_scan_16m(ws, words, 46080, 1960000u, 9800u, 2500000.0f, 0.0f, &out);
	if (!(rc == 1 && out.cells[0].psc == 104u && out.cells[0].code_group == 13u && out.cells[0].slot_idx == 7u)) {
		printf("  DBG test3: rc=%d psch=%.1f psc=%u g=%u s0=%u chip=%u cpich=%.1f cfo=%.0f\n",
		       rc, (double)out.psch_peak_db, (unsigned)out.cells[0].psc,
		       (unsigned)out.cells[0].code_group, (unsigned)out.cells[0].slot_idx,
		       (unsigned)out.cells[0].slot_chip, (double)out.cells[0].cpich_snr_db,
		       (double)out.cells[0].cfo_hz);
	}
	assert(rc == 1 && out.cells[0].psc == 104u && out.cells[0].code_group == 13u && out.cells[0].slot_idx == 7u);
	printf("[TEST 3] offset_2p5mhz_cpich_16m: PSC=%u G=%u s0=%u cfo=%.0fHz tau=%.1fns OK\n",
	       (unsigned)out.cells[0].psc, (unsigned)out.cells[0].code_group,
	       (unsigned)out.cells[0].slot_idx, (double)out.cells[0].cfo_hz,
	       (double)out.cells[0].tau_rms_ns);
}

static void test4_bch_full_20ms_tti(noumts_ws_t *ws)
{
	static float chips[30 * NOUMTS_CHIPS_SLOT][2];
	static uint32_t words[46080];
	uint8_t info[NOUMTS_BCH_BITS];
	memset(info, 0, sizeof(info));
	uint16_t sfn_in = 1342u;
	uint16_t sfnp = sfn_in >> 1;
	for (int k = 0; k < 11; k++) info[k] = (uint8_t)((sfnp >> (10 - k)) & 1u);
	info[12] = 1u; info[13] = 1u; /* pt = 6 */
	uint8_t sb[NOUMTS_SLOTS_TTI][18];
	noumts_bch_encode(info, sb);
	float llr[NOUMTS_SLOTS_TTI][18];
	uint8_t val[NOUMTS_SLOTS_TTI];
	memset(llr, 0, sizeof(llr));
	memset(val, 0, sizeof(val));

	/* Capture both 10 ms halves using staggered 4-slot windows (PSC=72, G9) */
	for (int half = 0; half < 2; half++) {
		for (int s0 = 0; s0 < 15; s0 += 3) {
			memset(chips, 0, sizeof(chips));
			synth_umts_chips(ws, 72u, (uint8_t)s0, 4u, (uint8_t)half, sb, 110.0f, chips);
			chips_to_16m_words(chips, 4 * NOUMTS_CHIPS_SLOT, 128, -11500.0f, 18.0f, 0.0f, 0.0f, 0.0f, words, 46080);
			int rc = noumts_extract_pccpch_slots(ws, words, 46080, 0.0f, -11500.0f, 72u,
							     (uint8_t)s0, 128u, 0u, (uint8_t)half, llr, val);
			assert(rc == 0);
		}
	}
	uint16_t sfn_out = 0u;
	uint8_t pt = 0u;
	assert(noumts_decode_bch_tti(ws, llr, val, &sfn_out, &pt) == 1);
	assert(sfn_out == sfn_in && pt == 6u);
	printf("[TEST 4] pccpch_bch_full_20ms_tti_crc16: SFN=%u pt=%u slots=30/30 CRC16 OK\n",
	       (unsigned)sfn_out, (unsigned)pt);
}

static void test5_bch_staggered_erasures(noumts_ws_t *ws)
{
	uint8_t info[NOUMTS_BCH_BITS];
	memset(info, 0, sizeof(info));
	uint16_t sfn_in = 2046u;
	uint16_t sfnp = sfn_in >> 1;
	for (int k = 0; k < 11; k++) info[k] = (uint8_t)((sfnp >> (10 - k)) & 1u);
	uint8_t sb[NOUMTS_SLOTS_TTI][18];
	noumts_bch_encode(info, sb);
	float llr[NOUMTS_SLOTS_TTI][18];
	uint8_t val[NOUMTS_SLOTS_TTI];
	int kept = 0;
	for (int s = 0; s < 30; s++) {
		val[s] = (uint8_t)((s % 3) != 2); /* drop 10/30 = 33% erasures */
		kept += val[s];
		for (int b = 0; b < 18; b++) {
			llr[s][b] = (sb[s][b] ? -1.8f : 1.8f) + 0.35f * rand_n();
		}
	}
	uint16_t sfn_out = 0u;
	assert(kept == 20 && noumts_decode_bch_tti(ws, llr, val, &sfn_out, NULL) == 1);
	assert(sfn_out == sfn_in);
	printf("[TEST 5] pccpch_bch_staggered_erasure_tti: SFN=%u slots=%d/30 (33%% erased) CRC16 OK\n",
	       (unsigned)sfn_out, kept);
}

static void test6_adjacent_lte_coexistence(noumts_ws_t *ws)
{
	static float chips[5 * NOUMTS_CHIPS_SLOT][2];
	static uint32_t words[46080];
	memset(chips, 0, sizeof(chips));
	synth_umts_chips(ws, 72u, 2u, 5u, 0u, NULL, 75.0f, chips); /* G9, PSC=72 */
	chips_to_16m_words(chips, 5 * NOUMTS_CHIPS_SLOT, 200, -7200.0f, 18.0f, 0.0f, 0.0f, 0.0f, words, 46080);
	/* Inject +10 dB adjacent 5 MHz LTE OFDM-like blocker centered at +5.0 MHz */
	for (int k = 0; k < 46080; k++) {
		const float ii0 = (float)((int32_t)(words[k] << 12) >> 22);
		const float qq0 = (float)((int32_t)(words[k] << 22) >> 22);
		float lr = 0.0f, li = 0.0f;
		for (int t = -10; t <= 10; t++) {
			const float f = 5.0e6f + (float)t * 225000.0f;
			const float ph = 2.0f * (float)M_PI * f * (float)k / NOUMTS_FS_16M + (float)t * 1.7f;
			lr += cosf(ph);
			li += sinf(ph);
		}
		words[k] = pack_10b(ii0 + 28.0f * lr, qq0 + 28.0f * li);
	}
	noumts_scan_out_t out;
	int rc = noumts_scan_16m(ws, words, 46080, 1957500u, 9787u, 0.0f, 0.0f, &out);
	assert(rc == 1 && out.cells[0].psc == 72u && out.cells[0].code_group == 9u);
	printf("[TEST 6] adjacent_lte_coexistence_16m: +10dB LTE@+5MHz, PSC=%u cpich=%.1fdB OK\n",
	       (unsigned)out.cells[0].psc, (double)out.cells[0].cpich_snr_db);
}

static void test7_fault_injections(noumts_ws_t *ws)
{
	static uint32_t words[46080];
	noumts_scan_out_t out;
	int rej = 0;

	/* 1. Pure AWGN */
	for (int k = 0; k < 46080; k++) words[k] = pack_10b(50.0f * rand_n(), 50.0f * rand_n());
	if (noumts_scan_16m(ws, words, 46080, 1958400u, 9792u, 0.0f, 0.0f, &out) == 0) rej++;

	/* 2. CW tone + clock harmonic */
	for (int k = 0; k < 46080; k++) {
		const float ph = 2.0f * (float)M_PI * 1.2e6f * (float)k / NOUMTS_FS_16M;
		words[k] = pack_10b(200.0f * cosf(ph), 200.0f * sinf(ph));
	}
	if (noumts_scan_16m(ws, words, 46080, 1968000u, 9840u, 0.0f, 0.0f, &out) == 0) rej++;

	/* 3. Short buffer */
	if (noumts_scan_16m(ws, words, 1000, 1958400u, 9792u, 0.0f, 0.0f, &out) < 0) rej++;

	/* 4. NULL pointers */
	if (noumts_scan_16m(NULL, words, 46080, 1958400u, 9792u, 0.0f, 0.0f, &out) < 0) rej++;

	/* 5. Wideband multi-tone OFDM-like blocker (no CDMA) */
	for (int k = 0; k < 46080; k++) {
		float lr = 0.0f, li = 0.0f;
		for (int t = -12; t <= 12; t++) {
			const float ph = 2.0f * (float)M_PI * ((float)t * 180000.0f) * (float)k / NOUMTS_FS_16M + (float)(t * t);
			lr += cosf(ph); li += sinf(ph);
		}
		words[k] = pack_10b(25.0f * lr, 25.0f * li);
	}
	if (noumts_scan_16m(ws, words, 46080, 1937500u, 9687u, 0.0f, 0.0f, &out) == 0) rej++;

	/* 6. All-zero erased BCH TTI */
	float llr[NOUMTS_SLOTS_TTI][18];
	uint8_t val[NOUMTS_SLOTS_TTI];
	memset(llr, 0, sizeof(llr));
	memset(val, 0, sizeof(val));
	uint16_t sfn = 0u;
	if (noumts_decode_bch_tti(ws, llr, val, &sfn, NULL) == 0) rej++;

	/* 7. Random noise BCH LLRs */
	for (int s = 0; s < 30; s++) {
		val[s] = 1u;
		for (int b = 0; b < 18; b++) llr[s][b] = rand_n();
	}
	if (noumts_decode_bch_tti(ws, llr, val, &sfn, NULL) == 0) rej++;

	assert(rej == 7);
	printf("[TEST 7] fault_injections: %d/7 rejected (0 false UMTS locks)\n", rej);
}

static void test8_sttd_2tx_alamouti_bch_8m_i8(noumts_ws_t *ws)
{
	static float chips[30 * NOUMTS_CHIPS_SLOT][2];
	static int8_t bursts[10][23040 * 2];
	uint8_t info[NOUMTS_BCH_BITS];
	memset(info, 0, sizeof(info));
	const uint16_t sfn_in = 1784u;
	const uint16_t sfnp = sfn_in >> 1;
	for (int k = 0; k < 11; k++) info[k] = (uint8_t)((sfnp >> (10 - k)) & 1u);
	info[13] = 1u; info[14] = 1u; /* pt = 3 */
	uint8_t sb[NOUMTS_SLOTS_TTI][18];
	noumts_bch_encode(info, sb);
	memset(chips, 0, sizeof(chips));
	synth_umts_sttd_tti(ws, 476u, sb, 36.0f, 0.90f, 0.25f, -0.45f, 0.50f, chips);

	/* Slice into realistic 2.88 ms bursts separated by 1.35 ms copy gaps (~68% duty) */
	const int n_tot = 30 * (int)NOUMTS_CHIPS_SLOT;
	const double step_chips = (2.88 + 1.35) * 3840.0;
	const float ratio = NOUMTS_CHIP_RATE / 8000000.0f;
	const float f_off = 5050.0f;
	for (int b = 0; b < 10; b++) {
		const double start_c = (double)b * step_chips;
		for (int k = 0; k < 23040; k++) {
			const double p = start_c + (double)k * (double)ratio;
			int i0 = (int)floor(p);
			while (i0 < 0) i0 += n_tot;
			const int ia = i0 % n_tot, ib = (i0 + 1) % n_tot;
			const float fr = (float)(p - floor(p));
			const float cr = chips[ia][0] + (chips[ib][0] - chips[ia][0]) * fr;
			const float ci = chips[ia][1] + (chips[ib][1] - chips[ia][1]) * fr;
			const float ang = 2.0f * (float)M_PI * f_off * (float)(start_c / 3.84e6 + (double)k / 8.0e6);
			const float cs = cosf(ang), sn = sinf(ang);
			int ii = (int)lrintf(cr * cs - ci * sn + 6.0f * rand_n());
			int qq = (int)lrintf(cr * sn + ci * cs + 6.0f * rand_n());
			if (ii > 127) ii = 127;
			if (ii < -127) ii = -127;
			if (qq > 127) qq = 127;
			if (qq < -127) qq = -127;
			bursts[b][2 * k] = (int8_t)ii;
			bursts[b][2 * k + 1] = (int8_t)qq;
		}
	}
	noumts_scan_out_t so;
	const int rc = noumts_scan_8m_i8(ws, bursts[0], 23040, 1947500u, 9737u, 0.0f, 0.0f, &so);
	assert(rc == 1 && so.n_cells == 1u);
	assert(so.cells[0].psc == 476u && so.cells[0].sttd == 1u);
	const int anc_ppos = (int)so.cells[0].slot_chip * 2;
	const int anc_slot = (int)so.cells[0].slot_idx;
	float llr[NOUMTS_SLOTS_TTI][18];
	uint8_t bv[NOUMTS_SLOTS_TTI][18], sv[NOUMTS_SLOTS_TTI];
	memset(llr, 0, sizeof(llr));
	memset(bv, 0, sizeof(bv));
	memset(sv, 0, sizeof(sv));
	for (int b = 0; b < 10; b++) {
		const double off_c = (double)b * step_chips;
		const double pred_abs_sl = (double)anc_slot + off_c / 2560.0;
		const int pred_sl_i = (int)floor(pred_abs_sl);
		const int32_t f_cur = (pred_sl_i >= 0) ? (pred_sl_i / 15) : ((pred_sl_i - 14) / 15);
		const uint8_t sl_mod = (uint8_t)(pred_sl_i - f_cur * 15);
		const int pred_ppos = anc_ppos - (int)lrint((pred_abs_sl - (double)pred_sl_i) * 5120.0);
		int best_ppos = pred_ppos;
		const int ns = noumts_track_slot_8m_i8(ws, bursts[b], 23040, 0.0f, so.cells[0].cfo_hz,
						       476u, sl_mod, pred_ppos, &best_ppos, NULL, NULL);
		assert(ns > 512);
		(void)noumts_accum_pccpch_iq768(ws, ns, best_ppos, sl_mod, f_cur, 476u,
						so.cells[0].cfo_hz, 1u, 0, llr, bv);
	}
	int bits_rx = 0;
	for (int s = 0; s < 30; s++) {
		int c = 0;
		for (int k = 0; k < 18; k++) c += bv[s][k];
		if (c >= 2) sv[s] = 1u;
		bits_rx += c;
	}
	uint16_t sfn_out = 0u;
	uint8_t pt_out = 0u;
	const int ok = noumts_decode_bch_tti(ws, llr, sv, &sfn_out, &pt_out);
	assert(ok == 1 && sfn_out == sfn_in && pt_out == 3u);
	printf("[TEST 8] sttd_2tx_alamouti_bch_8m_i8: PSC=476 STTD=1 SFN=%u pt=%u bits=%d/540 CRC16 OK\n",
	       (unsigned)sfn_out, (unsigned)pt_out, bits_rx);
}

int main(void)
{
	static noumts_ws_t ws;
	noumts_init(&ws);
	test1_codes_crc16_viterbi(&ws);
	test2_cold_cfo_multipath_16m(&ws);
	test3_offset_channel_16m(&ws);
	test4_bch_full_20ms_tti(&ws);
	test5_bch_staggered_erasures(&ws);
	test6_adjacent_lte_coexistence(&ws);
	test7_fault_injections(&ws);
	test8_sttd_2tx_alamouti_bch_8m_i8(&ws);
	printf("ALL NOUMTS TESTS PASSED\n");
	return 0;
}
