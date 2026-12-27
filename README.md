# NoUMTS

**Receive-only 3GPP TS 25.211 / 25.212 / 25.213 3G UMTS / WCDMA (`3.84 Mcps` Direct-Sequence CDMA) receiver for bare ESP32-S3 (`16 MS/s` raw 10-bit IQ, zero external SDR).**

Built as part of [`P1R4N351/Piranesi-SDR-Suite v14.0.0`](https://github.com/P1R4N351/Piranesi-SDR-Suite/releases/tag/v14.0.0), completing all four cellular generations (`2G GSM + 3G UMTS + 4G LTE + NB-IoT + 5G NR`) on one bare Wi-Fi MCU — **64 days before Bell and Telus Canada shut down their final national 3G UMTS networks on March 1, 2027**.

## Key Properties

- **Strictly receive-only:** `NOUMTS_RX_ONLY=1`; zero TX/DAC symbols in linked binaries.
- **Zero-PII PHY boundary:** Extracts only public physical-layer broadcast sync, pilot, timing, and multipath metadata (`rf_khz`, `uarfcn`, `psc 0..511`, `code_group 0..63`, `slot_idx 0..14`, `slot_chip 0..2559`, `sttd`, `psch_snr_db`, `ssch_score`, `ec_io_db`, `cpich_snr_db`, `cfo_hz`, `cfo_ppm`, `tau_rms_ns`, `cir_db[8]`, `bch_ok`, `bch_slots_rx`, `sfn 0..4094`). Never decodes or emits `MCC`, `MNC`, `LAC`, `RAC`, `CellID`, `IMSI`, `TMSI`, `P-TMSI`, voice, or SMS.
- **Footprint (Xtensa ESP32-S3, `esp-idf v6.1.1`):** `16,885 B` (`16.49 KiB`) `.text + .rodata`, **`0 B` `.bss`**, zero `malloc`.
- **NASA Power-of-Ten compliant:** All functions `<= 60` lines (`P10_FN_LEN_CHECK bad=0`), static bounds on all loops, zero compiler warnings (`-std=c11 -O2 -Wall -Wextra -Werror -Wconversion -Wno-sign-conversion`).

## Verified 3GPP Specifications (ETSI V18.0.0)

- **TS 25.213 Table 4 (`64 × 15` SSC allocation):** `W=3` consecutive slots yield `960/960` unique `(code_group 0..63, slot0 0..14)` hypotheses (`dups=0`).
- **TS 25.213 §5.2.2 Gold scrambling & OVSF:** GF(2) matrix-jump LFSRs for `S_dl,n(i) = Z_n(i) + j*Z_n((i+131072) mod 262143)` and `C_ch,256,1` (`128×(+1), 128×(-1)`).
- **TS 25.211 Fig 14 Antenna-2 CPICH:** Exact 150-symbol orthogonal modulation pattern enabling STTD-invariant differential CFO estimation and closed-form `(h1, h2)` separation (`S_p / S_m`).
- **TS 25.211 §5.3.1.1.1 & §5.3.3.3.1 STTD P-CCPCH:** Alamouti 2-Tx MRC combining including even-to-odd cross-slot pairing with CFO phase derotation and slot-14 dual-antenna non-STTD final symbol.
- **TS 25.212 §4.2.1.2, Fig 3, Table 7:** Reverse-order `CRC-16` (`0x11021`), `r=1/2 K=9` convolutional coding (`G0 = 0561_8 / 0x11Du`, `G1 = 0753_8 / 0x1AFu`), 1st interleaver (`C1=2`), 2nd interleaver (`C2=30, R2=9`, `P2[30]`).

## Live Dual-Site Over-the-Air Results (Zero External SDR)

Both independent bare ESP32-S3 platforms converged on the same live **`1947.5 MHz` (`UARFCN 9737`, `1945.0–1950.0 MHz`)** Band II PCS-1900 3G UMTS carrier (`sttd=0`) with clean nulls across Band IV AWS and Band III DCS-1800:

| Capture | Band | `UARFCN` / Freq | `PSC` (`grp`) | `STTD` | `Ec/Io` | `CPICH SNR` | `CFO` | `tau_rms` | Single-TTI `BCH` |
|---|---|---|---:|---:|---:|---:|---:|---:|---|
| Home (`M5StickS3`, final) | B2 PCS-1900 | `9737` / `1947.5 MHz` | `476` (`59`) | `0` | `-7.8 dB` | **`+16.3 dB`** | `+5,469 Hz` (`+2.81 ppm`) | `58.0 ns` | `0/1` (`212/540` bits, `dt=8.96 ms`) |
| Workshop (`Watcher seq=45`, final) | B2 PCS-1900 | `9737` / `1947.5 MHz` | `370` (`46`) | `0` | `-10.9 dB` | **`+13.2 dB`** | `+707 Hz` (`+0.36 ppm`) | `110.7 ns` | `0/1` (`rx=12`, `0` false cands) |
| Home (`M5StickS3`, control) | B4 AWS | — | — | — | — | — | — | — | `0` locks (`max_p=13.2 dB`) |
| Workshop (`Watcher seq=44`, control) | B4 AWS | — | — | — | — | — | — | — | `0` locks (`max_p=11.1 dB`) |
| Home (`M5StickS3`, control) | B3 DCS-1800 | — | — | — | — | — | — | — | `0/28` P-SCH (`max_p=7.7 dB`) |

### Key `v14.0.0-pre -> v14.0.0-final` Ablations
- Implementing exact TS 25.211 Fig 14 Antenna-2 CPICH corrected false `sttd=1 -> sttd=0` on both sites and lifted `CPICH SNR` by **`+2.1 dB`** (Home) and **`+2.3 dB`** (Workshop).
- Setting `cfo_hint=0.0f` (removing double correction already applied via `esp_sdr_set_freq_corr_ppb`) and tightening the lock gate (`nc >= 8.5 dB && coh >= 12.0 dB`) eliminated the uncorroborated `seq=43` `1974.0 MHz` `PSC=345` noise candidate (`7.2 dB`, `rx=0`).
- Optimizing `umts_copy_span_2to1_i8` (`IRAM_ATTR` + `O3` + `uint32_t blk[64]` staging) cut copy latency `2×` (`dt=13.63 -> 8.96 ms`: `cap=3.53 ms, cpy=5.44 ms`, `32.1%` duty cycle), raising single-TTI BCH coverage from `154/540` to **`212/540` bits** (`3/3` sweeps locked `10/10` bursts; honestly below the `270/540` Viterbi erasure bound — zero-copy capture ceiling is `~440/540` bits at `81.6%` duty cycle).

## Build & Test

```sh
make clean && make test
```

Host test suite (`8/8` PASS, zero warnings, `P10_FN_LEN_CHECK bad=0`):
1. `codes_gold_hadamard_crc16_viterbi`
2. `psch_ssch_cpich_cold_cfo_16m`
3. `offset_2p5mhz_cpich_16m`
4. `pccpch_bch_full_20ms_tti_crc16`
5. `pccpch_bch_staggered_erasure_tti`
6. `adjacent_lte_coexistence_16m` (`+10 dB` adjacent 5 MHz LTE @ `+5 MHz`)
7. `fault_injections` (`7/7` rejected, `0` false UMTS locks)
8. `sttd_2tx_alamouti_bch_8m_i8` (`PSC=476, STTD=1, SFN=1784, pt=3, 374/540 bits, 68% duty`)

## License

`AGPL-3.0-or-later`.
