# Simu5G RLC — Specification Gap Analysis

**Scope:** the Simu5G RLC layer (`src/simu5g/stack/rlc/`) audited against the 3GPP RLC
specifications.
**Specs:** TS 38.322 (NR RLC) and TS 36.322 (LTE RLC).
**Branch:** `dev-ta` / `dev-ta-clean` (code identical on both).
**Date:** 2026-07-01.

The RLC entities are unified per direction and dispatch on the `soFraming` flag:
`soFraming=false` selects the LTE TS 36.322 path, `soFraming=true` selects the NR
TS 38.322 path. Gaps are noted per path where they differ.

## How this was verified

- Ground-truth field layouts, procedures, timers and state variables were extracted
  directly from the two spec documents.
- Each spec-mandated mechanism was checked against the source (AM TX/RX, UM TX/RX, the
  sliding-window/reassembly/retransmission buffers, `BearerManagement`, the NED parameter
  surface).
- Every code location cited below (`file:line`) was read. The Tier-1 findings and the
  absence of re-establishment / SDU-discard were confirmed first-hand in the source.

## Executive summary

The NR (`soFraming=true`) data path is a genuine, near-complete state-machine
implementation of TS 38.322 §5.2 / §5.3: SO segmentation, byte-coverage reception windows,
`t-Reassembly` / `t-StatusProhibit`, polling, and full ACK_SN + NACK / NACK_range / SO
STATUS construction are all present and correct.

The gaps cluster in three areas:

1. **ARQ-failure handling** — `maxRetxThreshold` is counted but never *indicated* to upper
   layers, so radio-link failure is invisible; and a partial-fit retransmission drops the
   un-sent tail of a NACKed byte range.
2. **Lifecycle procedures** — there is no RLC re-establishment procedure, and no
   upper-layer (PDCP) SDU-discard path.
3. **The LTE AM path** — an approximation (local-timer whole-PDU retransmission, periodic
   STATUS) rather than spec ARQ (no P bit, no `t-PollRetransmit`, no `t-StatusProhibit`, no
   SO re-segmentation).

Everything else is either spec-faithful or an accepted modeling simplification.

## Status summary

| # | Mechanism | Spec | NR (`soFraming=true`) | LTE (`soFraming=false`) |
|---|-----------|------|-----------------------|--------------------------|
| 1 | `maxRetxThreshold` → RLF / upper-layer indication | 38.322 §5.3.2 / 36.322 §5.2.1 | **Detected, not indicated** (silent stop) | **Missing** (silent discard) |
| 2 | RLC re-establishment | 38.322 §5.1.2 / 36.322 §5.4 | **Missing** | **Missing** |
| 3 | Retransmission re-segmentation (partial-fit NACK) | 38.322 §5.3.2 | **Broken** (drops un-sent tail) | **Missing** (whole-PDU only) |
| 4 | Polling (P bit) / `t-PollRetransmit` | 38.322 §5.3.3 / 36.322 §5.2.2 | Implemented | **Missing** |
| 5 | STATUS trigger by poll + `t-StatusProhibit` | 38.322 §5.3.4 / 36.322 §5.2.3 | Implemented | **Missing** (interval-based) |
| 6 | Upper-layer (PDCP) SDU discard | 38.322 §5.4 / 36.322 §5.3 | **Missing** | **Missing** |
| 7 | Byte-coverage payload reassembly | 38.322 §5.2.2/§5.2.3 | Simplified (coverage real, payload faked) | n/a |
| 8 | `t-RxDiscard` (RX discard timer) | 38.322 §5.2.3.2.5 | **Missing** | n/a |
| 9 | STATUS PDU size scales with NACK count | 38.322 §5.3.4 / 36.322 §5.3.4 | Implemented | Simplified (flat size) |
| 10 | TX window stalling | 38.322 §5.2 | Implemented | Implemented |
| 11 | Reception windows / reordering / delivery | 38.322 §5.2.2/§5.2.3, 36.322 §5.1.2 | Implemented | Implemented (UM in-order) |
| 12 | Data-volume for BSR (SDU+segment+retx+STATUS) | 38.322 §5.5 | Implemented | Simplified (omits STATUS bytes) |
| 13 | SN field length threading | 38.322 §6.2 | Implemented | Implemented |
| 14 | AM `sn-FieldLength` independently configurable | 38.322 §7 | Simplified (derived from window) | Simplified |
| 15 | Transparent Mode (TM) data transfer | 38.322 §5.2.1 / 36.322 §5.2 | Implemented (pass-through) | Implemented (pass-through) |

---

## Tier 1 — Real behavioral omissions

### 1. `maxRetxThreshold` → no RLF / upper-layer indication
**Spec:** TS 38.322 §5.3.2, TS 36.322 §5.2.1 — on `RETX_COUNT == maxRetxThreshold`, the AM
entity shall indicate to upper layers that the maximum number of retransmissions has been
reached (RRC uses this to declare radio-link failure).

**Code:** NR counts `RETX_COUNT` in `RlcSduRetransmissionBuffer::addNack`
(`src/simu5g/stack/rlc/am/RlcSduRetransmissionBuffer.cc:38`); on exhaustion `addNack`
returns `false` and `handleControlPacketNr` sets only a local
`radioLinkFailureDetected_ = true` (`src/simu5g/stack/rlc/am/AmTxQueue.cc:1003`). Its sole
effect is that the entity silently stops transmitting
(`src/simu5g/stack/rlc/am/AmTxQueue.cc:760`). The flag never propagates to RRC/MAC/PDCP
(all uses are internal to `AmTxQueue.cc`). On the LTE path there is no threshold handling at
all — `pduTimerHandle` simply `discard()`s the SDU and advances the window
(`src/simu5g/stack/rlc/am/AmTxQueue.cc:709`).

**Impact:** radio-link failure is invisible to the rest of the stack. A UE that can never
deliver an SDU goes quiet (NR) or silently loses data (LTE) instead of triggering an RLF /
re-establishment. `maxRtxThreshold` behaves as a silent data-loss knob, not an RLF trigger.

**Classification:** genuine omission.

### 2. No RLC re-establishment procedure
**Spec:** TS 38.322 §5.1.2, TS 36.322 §5.4 — on re-establishment the entity discards all
SDUs/segments/PDUs, stops and resets all timers, and resets all state variables to initial
values; the RX side must first reassemble and deliver SDUs with SN below the highest
received *before* discarding.

**Code:** no re-establishment entry point exists anywhere in the RLC tree. At handover,
`HandoverController::deleteOldBuffers` (`src/simu5g/stack/rrc/HandoverController.cc:474`)
calls `BearerManagement::deleteLocalRlcQueues`, which raw-`deleteModule()`s each entity
(`src/simu5g/stack/rrc/BearerManagement.cc:479`) and recreates fresh ones on demand.
`BearerManagement` has no reset method.

**Impact:** the delete-and-recreate approximates "reset state variables" by destroying the
entity, but it skips the mandated RX reassemble-and-deliver flush and silently drops all
buffered SDUs, in-flight retransmissions, and partially-reassembled RX segments — so a
handover loses data the spec would have salvaged. An RRC reconfiguration that *keeps* the
entity leaves its state fully persistent (no reset path at all).

**Classification:** genuine omission (the delete-and-recreate is a reasonable simulation
shortcut, but the missing RX flush-before-discard inflates handover packet loss).

### 3. NR AM retransmission drops the un-sent tail of a partial-fit NACK
**Spec:** TS 38.322 §5.3.2 — a NACKed SDU/segment that does not fit the grant is segmented
and the remainder retransmitted later; the whole NACKed byte range must eventually be
retransmitted.

**Code:** `sendRetransmission` pulls one `RetxTask [soStart,soEnd]`
(`src/simu5g/stack/rlc/am/AmTxQueue.cc:935`) and calls `getRetransmissionSegment`, which
carves only `[start, start+min(grant,len)]`
(`src/simu5g/stack/rlc/am/RlcSduSlidingWindowTransmissionBuffer.cc:131`). It then
unconditionally calls `rtxBuffer_->markRetransmitted(next)`
(`src/simu5g/stack/rlc/am/AmTxQueue.cc:976`), which erases the **entire** task from
`pendingRetx_` (`src/simu5g/stack/rlc/am/RlcSduRetransmissionBuffer.h:69`). There is no
re-insertion of the remainder `[start+bytesToTransfer, soEnd]`.

**Impact:** when a NACKed range is larger than the grant, only the first grant-sized chunk
is retransmitted and the remainder is dropped from the retransmission engine. It is
recovered only when the receiver NACKs the still-missing bytes in its *next* STATUS report —
one chunk per round-trip — and every re-NACK increments `RETX_COUNT`. Under large-SDU +
small-grant loss, ARQ crawls and can trip `maxRetxThreshold` prematurely, which (given
finding #1) manifests as a silent stall. Not exercised by the small-SDU VoIP-AM tests, so
latent.

**Classification:** broken implementation of a spec-mandated feature.

---

## Tier 2 — LTE AM approximation + missing discard

### 4. LTE AM: no polling, no `t-PollRetransmit`, no `t-StatusProhibit`, no SO re-segmentation
**Spec:** TS 36.322 §5.2.2.1 / §5.2.2.3 / §5.2.3 — LTE AM sets the P bit against
`PDU_WITHOUT_POLL`/`BYTE_WITHOUT_POLL` vs `pollPDU`/`pollByte`, records `POLL_SN`, forces a
poll on buffer-empty / window-stall, runs `t-PollRetransmit`, and triggers STATUS on
reception of a poll rate-limited by `t-StatusProhibit`.

**Code:** `LteRlcAmPdu` has no P/poll field (`src/simu5g/stack/rlc/packet/LteRlcPdu.msg`);
retransmission is driven by a local per-PDU `pduRtxTimeout_` `TMultiTimer`
(`src/simu5g/stack/rlc/am/AmTxQueue.cc:685`) with whole-PDU resend. STATUS is triggered by
out-of-sequence reception and a periodic interval, throttled by an ad-hoc `ackReportInterval`
(`src/simu5g/stack/rlc/am/AmRxQueue.cc:549`), not by `t-StatusProhibit`. A retransmitted PDU
too large for the grant is sent as a 1-bit placeholder
(`src/simu5g/stack/rlc/am/AmTxQueue.cc:590`) rather than re-segmented.

**Impact:** LTE AM delivers correctly but its ARQ timing and overhead are not spec-faithful.
(The NR path implements all of these — see the appendix.)

**Classification:** simplification (functional but not spec ARQ).

### 5. No upper-layer (PDCP) SDU discard
**Spec:** TS 38.322 §5.4 / TS 36.322 §5.3 — when PDCP indicates discard of an SDU, the TX
entity removes that SDU (or its untransmitted segments) from the TX buffer if no part has
been submitted to lower layers (AM must not leave an SN gap).

**Code:** no PDCP→RLC discard call exists; PDCP "discard" is only RX-side duplicate dropping
(`src/simu5g/stack/pdcp_rrc/NrRxPdcpEntity.cc`). The UM TX `removeDataFromQueue`/`clearQueue`
(`src/simu5g/stack/rlc/um/UmTxEntity.h:104`) are invoked only for queue overflow and D2D
mode-switch, never for a targeted SDU discard.

**Impact:** a PDCP `discardTimer` cannot prune stale RLC SDUs, so a congested bearer keeps
transmitting SDUs PDCP has already given up on (over-counts offered load, delays fresher
data). Low severity for typical Simu5G traffic that does not model PDCP discard timers.

**Classification:** genuine omission, low severity.

---

## Tier 3 — Fidelity simplifications (accepted)

- **Byte-coverage payload reassembly is faked.** The interval bookkeeping tracks/merges
  overlapping `[start,end]` ranges and detects completion at `[0,totalLength-1]` correctly,
  but the SDU payload is not stitched from segments — every segment packet carries the whole
  SDU and the buffer keeps the last-arriving pointer
  (`src/simu5g/stack/rlc/um/RlcUmReceptionBuffer.cc:60`, flagged `// TODO`). This works only
  because the TX duplicates the full SDU into each segment; coverage/timing is faithful,
  literal byte reassembly is not.
- **LTE AM STATUS PDU is a flat size** — it does not grow with the NACK count
  (`src/simu5g/stack/rlc/am/AmRxQueue.cc:586`), and the STATUS-byte contribution is omitted
  from the LTE BSR/data-volume figure. (The flat `RLC_HEADER_UM`/`RLC_HEADER_AM` values are
  documented in `src/simu5g/common/LteCommon.h`.)
- **`t-RxDiscard` (NR AM) is absent** (TS 38.322 §5.2.3.2.5); only relevant when SDU discard
  is configured.
- **LTE SNs never wrap** — the LTE UM/AM RX uses `index = tsn - firstSeqNum_` with no
  modulo-2^SN arithmetic (`src/simu5g/stack/rlc/um/UmRxEntity.cc:200`,
  `src/simu5g/stack/rlc/am/AmRxQueue.cc:301`). Negligible in practice.
- **AM `sn-FieldLength` is derived from `AM_Window_Size`**
  (`snBits = log2(window)+1`, `src/simu5g/stack/rlc/am/AmTxQueue.cc:85`) rather than
  configured independently — numerically consistent, dependency inverted vs. spec.
- **TM lifecycle edges** — no TM re-establishment and no per-PDU grant-size check
  (`src/simu5g/stack/rlc/tm/TmTxEntity.cc:83`). Acceptable for BCCH/PCCH/CCCH control PDUs.

---

## Tier 4 — Minor off-by-ones in implemented features (defects, not spec gaps)

- **NR poll counter** uses strictly-greater `pduWithoutPoll_ > pollPdu_`
  (`src/simu5g/stack/rlc/am/AmTxQueue.cc:909`) where the spec is `>=` — polls one PDU late.
- **Retransmission segment length off-by-one:** `segmentSize = segment.end - segment.start`
  (`src/simu5g/stack/rlc/am/AmTxQueue.cc:856`) treats `end` as exclusive, but the retx path
  feeds an inclusive `soEnd = totalLength-1` (`src/simu5g/stack/rlc/am/AmTxQueue.cc:949`), so
  a retransmitted complete SDU is reported one byte short and mis-framed as a last segment.
  Benign for delivery (RX reassembly is offset-based and inclusive; payload is faked).
- **`RETX_COUNT` boundary** counting differs from the spec's increment-then-compare.
- **`UmTxEntity.ned` default** `sn_FieldLength = 10` under a comment reading "NR mode 6/12"
  (harmless — the NR profile overrides to 12).

---

## Appendix — verified correctly-implemented mechanisms

To scope the gaps, the following spec mechanisms were checked and found present and correct:

**NR UM (RX):** window/discard on arrival (§5.2.2.2.2); `RX_Next_Reassembly` /
`RX_Next_Highest` / `RX_Timer_Trigger` advance and `t-Reassembly` expiry with segment
discard (§5.2.2.2.3/.4); all three `t-Reassembly` stop and both start conditions; timer
configurable (default 80 ms) and honored.

**LTE UM (RX):** faithful `t-Reordering` reordering window with `VR(UR)`/`VR(UX)`/`VR(UH)`,
out-of-window discard, on-expiry advance-to-first-missing, and **in-order** delivery to PDCP
(§5.1.2.2).

**NR AM:** reception window / `RX_Next` / `RX_Highest_Status` (§5.2.3.2); `t-Reassembly`
expiry + STATUS-trigger interplay (§5.2.3.2.4 / §5.3.4); `t-StatusProhibit` with pending-
status coalescing (§5.3.4); full STATUS construction — ACK_SN + per-SDU NACKs with
`nackRange` coalescing and per-segment `soStart`/`soEnd`, size scaling with content
(§5.3.4); polling (P bit), `POLL_SN`, and `t-PollRetransmit` (§5.3.3); TX window stalling;
STATUS handling on TX (NACK marking + cumulative-ACK window advance, byte-range partial
NACK).

**Cross-cutting:** on-demand entity establishment and teardown; SN-field-length threaded
end-to-end (FlowControlInfo → header sizing → RX buffer); NR AM data-volume for BSR summing
new SDUs + segments + pending retx + buffered STATUS (§5.5); duplicate detection on every
path (NR UM by SN window + the complete-SDU HARQ-re-delivery guard; NR AM by SN + byte
coverage; LTE by SN + `snoMainPacket`).

---

## Recommended priorities

1. **RLF indication (#1)** and **RLC re-establishment (#2)** — the two gaps that change
   simulated behavior at the system level (failure detection, handover loss).
2. **Retransmission tail-drop (#3)** — a self-contained correctness fix; important before
   running constrained-grant lossy AM scenarios.
3. Tier 3–4 items are accepted modeling shortcuts or cosmetic; address opportunistically.
