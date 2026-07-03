# Draft: porting RLF detection→handling onto `dev-ta`

**Goal:** turn `dev-ta`'s dead-end RLF *detection* into an actual radio-link-failure
*handling* path, porting the intent of `v1.4.4-rlcam-br` commit `72ebb2708` onto `dev-ta`'s
rewritten mux/entity/`BearerManagement` architecture. This fills Tier-1 gap #1 from the RLC
spec gap analysis (TS 38.322 §5.3.2 / TS 36.322 §5.2.1: on max retransmissions the RLC entity
must *indicate* to upper layers).

**Status:** design draft with code sketches. Not yet implemented — it spans a PDCP-layer
change that must be compile- and run-verified. The sketches are ready to implement.

## Current state in `dev-ta`

- `AmTxQueue::radioLinkFailureDetected_` is set at `src/simu5g/stack/rlc/am/AmTxQueue.cc:1003`
  when `rtxBuffer_->addNack()` returns false (retransmission count exhausted, i.e.
  `RETX_COUNT == maxRetxThreshold`).
- Its only effect is that the entity early-returns from its send paths
  (`AmTxQueue.cc:760`, `:952`, `:965`, `:970`) — it **silently freezes**. Nothing reaches
  MAC/PDCP/RRC. `grep RadioLinkFailure` over `dev-ta` is empty.
- The reverse-MAC-connection hunks that `72ebb2708` also carried are **already in `dev-ta`**
  via commit `d48e55afa` ("mac: enable RLC-AM data and STATUS PDU flow over the RLC mux") —
  do **not** re-port those.
- Teardown primitives already exist: `BearerManagement::deleteLocalRlcQueues(nodeId, nrStack)`
  and `deleteLocalPdcpEntities(nodeId)` (`src/simu5g/stack/rrc/BearerManagement.h:99-100`).

## Target wiring

```
AmTxQueue (retx exhausted, AmTxQueue.cc:1003)
   └─ set radioLinkFailureDetected_   [already done]
   └─ NEW: notify local RLF handler with the peer MacNodeId
             │
             ▼
   BearerManagement::handleRadioLinkFailure(nodeId)     [NEW orchestrator]
             │  (deferred to a safe execution context — never delete modules mid-event)
             ├─ mac_->deleteQueuesRadioLinkFailure(nodeId)     [port from 72ebb2708, adapted]
             ├─ deleteLocalRlcQueues(nodeId, nrStack)          [exists]
             └─ deleteLocalPdcpEntities(nodeId)                [exists]
```

`72ebb2708` routed the notification as a `RadioLinkFailure`-tagged packet up through PDCP and
had PDCP call the teardown. On `dev-ta` the teardown already lives in `BearerManagement`, so
**Option B (call `BearerManagement` directly)** is cleaner than **Option A (tag + PDCP-RX
intercept)**. Both are sketched; Option B is recommended.

---

## Layer-by-layer changes

### 1. `RadioLinkFailure` tag — re-add (trivial)

`src/simu5g/stack/rlc/LteRlcDefs.msg` (or a small dedicated `.msg`). Only needed for Option A,
or if you want a typed marker on the frozen entity:

```
import inet.common.TagBase;
namespace simu5g;
class RadioLinkFailure extends inet::TagBase {
    int nodeId;   // peer MacNodeId whose link failed
}
```

### 2. `AmTxQueue`: notify on detection (the missing wire)

At `src/simu5g/stack/rlc/am/AmTxQueue.cc:1003`, where `radioLinkFailureDetected_ = true` is set,
add a one-shot notification. `AmTxQueue` knows the peer node id from `lteInfo_`
(`getDestId()` / `getSourceId()` as appropriate).

**Option B (recommended)** — resolve `BearerManagement` once and defer the teardown:

```cpp
if (!radioLinkFailureDetected_) {
    radioLinkFailureDetected_ = true;
    // Notify the local RRC/BearerManagement so it can tear the bearer down at a
    // safe point (NOT here — we are mid-STATUS-processing and must not delete
    // modules under our own feet).
    MacNodeId peer = ctrlInfoToDestId(lteInfo_);   // peer whose link failed
    auto *bm = check_and_cast<BearerManagement*>(getModuleByPath("^.^.rrc.bearerManagement"));
    bm->scheduleRadioLinkFailure(peer);            // NEW: enqueues a self-message
}
```

`scheduleRadioLinkFailure(nodeId)` posts a zero-delay self-message so the actual teardown runs
at the top of a fresh event, never inside RLC processing.

### 3. `BearerManagement`: the RLF orchestrator (NEW)

`src/simu5g/stack/rrc/BearerManagement.{h,cc}`:

```cpp
// BearerManagement.h
public:
    void scheduleRadioLinkFailure(MacNodeId nodeId);   // safe-context deferral
    void handleRadioLinkFailure(MacNodeId nodeId);     // actual teardown
private:
    cMessage *rlfTrigger_ = nullptr;
    std::set<MacNodeId> pendingRlfNodes_;

// BearerManagement.cc
void BearerManagement::scheduleRadioLinkFailure(MacNodeId nodeId) {
    Enter_Method_Silent();
    pendingRlfNodes_.insert(nodeId);
    if (!rlfTrigger_) rlfTrigger_ = new cMessage("rlfTrigger");
    if (!rlfTrigger_->isScheduled()) scheduleAt(simTime(), rlfTrigger_);
}
void BearerManagement::handleMessage(cMessage *msg) {
    if (msg == rlfTrigger_) {
        for (MacNodeId n : pendingRlfNodes_) handleRadioLinkFailure(n);
        pendingRlfNodes_.clear();
        return;
    }
    // ... existing handleMessage ...
}
void BearerManagement::handleRadioLinkFailure(MacNodeId nodeId) {
    EV << NOW << " BearerManagement::handleRadioLinkFailure - tearing down node " << nodeId << endl;
    if (mac_) mac_->deleteQueuesRadioLinkFailure(nodeId);   // MAC/HARQ, see §4
    deleteLocalRlcQueues(nodeId, /*nrStack=*/isNrStack_);   // exists — frees AM/UM/TM entities
    deleteLocalPdcpEntities(nodeId);                        // exists — frees PDCP entities
    // NOTE: no RRC re-establishment consumer exists — teardown only (see Open questions).
}
```

`deleteLocalRlcQueues` already `deleteModule()`s the `AmTxQueue`/`AmRxQueue` (whose destructors
free `txBuffer_`/`rtxBuffer_`/timers), so the frozen entity is disposed as part of this.

### 4. MAC/HARQ teardown — port from `72ebb2708` (moderate)

These classes still exist in `dev-ta` unchanged in shape. Port, dropping the debug churn:

- `LteMacBase.{h,cc}`: add `bool radioLinkFailurePending_ = false; MacNodeId pendingRLFNode_;`
  and, in `LteMacBase::fromPhy`, treat a feedback for a UE with no HARQ TX buffer as an RLF
  trigger instead of throwing.
- `LteMacEnb`/`LteMacUe`: `void deleteQueuesRadioLinkFailure(MacNodeId nodeId)` — interrupt and
  clear the MAC/HARQ TX/RX buffers for `nodeId`; `void informRadioLinkFailure(MacNodeId nodeId)`
  — set `radioLinkFailurePending_`/`pendingRLFNode_` and drain at the next up/down-gate boundary
  in `handleMessage` (the `72ebb2708` deferral pattern; can be subsumed by §3's deferral if the
  teardown is fully driven from `BearerManagement`).
- HARQ buffers — relax "throw on stale" to "drop and continue" so a frozen/torn-down peer's
  late feedback is ignored rather than aborting:
  - `src/simu5g/stack/mac/buffer/harq/LteHarqBufferTx.cc`
  - `src/simu5g/stack/mac/buffer/harq/LteHarqProcessRx.cc`
  - `src/simu5g/stack/mac/buffer/harq_d2d/LteHarqBufferRxD2D.cc`
  (These three relaxations are the most mechanical part — near-verbatim from `72ebb2708`.)

### 5. Option A (only if you prefer PDCP-mediated teardown)

Instead of §2 calling `BearerManagement`, have `AmTxQueue` emit a `RadioLinkFailure`-tagged
control packet up its `"out"` gate (`AmTxQueue.cc:575`/`:601` show the `send(pkt,"out")` idiom),
route it to the PDCP RX entity, and intercept it in
`src/simu5g/stack/pdcp/PdcpRxEntityBase.cc:20` / `LteRxPdcpEntity.cc:44`
(`handlePacketFromLowerLayer`), which then calls the §3 orchestrator. This is closer to
`72ebb2708` but adds a packet-routing hop for no benefit, since `BearerManagement` already owns
teardown. Not recommended.

---

## Open questions / risks

1. **No RRC re-establishment consumer.** Like upstream, this only *tears down* the bearer;
   nothing re-establishes it afterward (Tier-1 gap #2 stays open). If a scenario expects the UE
   to recover, that is separate work.
2. **NR vs LTE / gNB vs UE symmetry.** `deleteLocalRlcQueues(nodeId, nrStack)` takes an
   `nrStack` flag; confirm the RLF path passes the correct stack for the failing leg (a DC UE
   has both). The gNB side (`LteMacEnb`) and UE side (`LteMacUe`) both need
   `deleteQueuesRadioLinkFailure`.
3. **Detection trigger fidelity.** `dev-ta` sets the flag when `addNack` is rejected; verify
   that corresponds to `RETX_COUNT == maxRetxThreshold` and not merely a window/edge case, so
   RLF isn't declared spuriously (cf. the retransmission tail-drop finding, which can inflate
   `RETX_COUNT`).
4. **Execution-context safety.** The teardown `deleteModule()`s entities; it must run from the
   deferred self-message (§3), never synchronously inside RLC/PDCP processing.
5. **Fingerprints.** Behavior-changing on any config that currently reaches retx exhaustion;
   re-baseline after implementing.

## Effort estimate

| Part | Effort |
|---|---|
| `RadioLinkFailure` tag (§1) | Trivial (Option A only) |
| `AmTxQueue` notify (§2) | Small |
| `BearerManagement` orchestrator + deferral (§3) | Small–moderate (new, but uses existing primitives) |
| MAC `deleteQueuesRadioLinkFailure`/`informRadioLinkFailure` (§4) | Moderate (port + adapt) |
| HARQ drop-stale relaxations (§4) | Small (near-verbatim) |
| **Total** | **Moderate** — no PDCP rewrite needed with Option B |

Option B avoids the "significant PDCP rewrite" the earlier assessment flagged for a
literal `72ebb2708` port, because `dev-ta` already centralizes teardown in `BearerManagement`.

## Test plan

1. Build.
2. A lossy AM config that drives retransmissions to exhaustion (extend `VoIP-*-AM-Lossy` with a
   worse channel, or force a low `maxRtxThreshold`), assert the entity/bearer tears down and the
   sim does not crash or hang.
3. Confirm no RLF is declared on clean-channel AM configs (no spurious teardown).
4. Re-baseline affected fingerprints.

## Validation results (2026-07-01, implemented on `dev-ta-portfwd` commit `17e00fdde`)

**Builds and links** (release): the three new symbols
(`scheduleRadioLinkFailure`, `handleRadioLinkFailure`, `deleteQueuesRadioLinkFailure`)
are present in `libsimu5g.so`.

**No regression on normal operation**: `nr/standalone VoIP-DL-AM-Lossy` (default params,
5 s) runs to completion cleanly — the RLF path is inert when retransmissions recover.

**The RLF wiring fires correctly end-to-end.** Forcing exhaustion with
`--**.maxRtxThreshold=1 --**.maxHarqRtx=0` (disable MAC HARQ so raw loss reaches RLC), the
log shows the exact intended sequence:
```
[RLC RETX] Max retransmissions reached for SN=6
gnb.cellularNic.rlc-am-tx-2049-1 [CRITICAL] Radio Link Failure
0.429 BearerManagement::scheduleRadioLinkFailure - node 2049 (NR)
0.429 BearerManagement::handleRadioLinkFailure - tearing down node 2049 (NR)   [deferred event]
```
Detection → notify → deferred self-message → teardown all work, on the correct (NR) leg.

**Resolved — UE Context Release (option a), commit `c2b4e10a1`.** The first cut deleted the
bearer's entities but nothing stopped traffic, so the gNB's app kept generating DL packets for
the removed bearer and the next one hit `UpperMux::fromDataPort` →
`ASSERT2("TX entity not found …")` → segfault. Root cause: this mirrors
`HandoverController::deleteOldBuffers` exactly, but handover is only safe because it is paired
with **re-attachment to a new cell**, so the core stops routing DL traffic to the old node. A
standalone RLF has no such redirection.

The fix models the RRC **UE Context Release** consequence — after RLF the core path to the UE
is torn down, so incoming data is discarded rather than delivered:
- `Ip2Nic` gains `releasedUes_` + `releaseUe(nodeId)`. The gNB DL entry (`toStackBs`) and the
  UE UL entry (`toStackUe`) drop a packet whose peer is released **before** establishing/
  forwarding it, so nothing reaches a torn-down entity. `releaseUe` also forgets the peer's
  `establishedConnections_` (clean re-establishment if it ever re-attaches).
- `BearerManagement::handleRadioLinkFailure` calls `ip2nic->releaseUe(nodeId)` first (stop
  traffic), then the MAC/RLC/PDCP teardown.

**Re-validated** (same forced scenario, 10 s): the full sequence fires — RLC max-retx → RLF →
teardown → `Ip2Nic::releaseUe` → **386 DL packets dropped** — and the run **completes cleanly
(exit 0, 0 `ASSERT2`, 0 segfaults)**, versus the segfault before. A default-params run is
unchanged (the drop path is guarded by `releasedUes_.empty()`, so it is inert with no RLF).

## RRC re-establishment (reconnect), commit `4ee244f2a`

The release-to-IDLE outcome above is now the default; an optional **RRC re-establishment**
path (TS 38.331 §5.3.7) lets the UE recover. It is modeled by its spec timers on `Ip2Nic`:
`t311` (cell (re)selection; default `0s` = release-to-IDLE, unchanged) and `t301`
(RRCReestablishmentRequest → Complete; default `0.1s`). The procedure runs in two phases:

```
RLF → release → T311 (cell selection) → [suitable cell selected]
    → RRCReestablishmentRequest → T301 (request → complete)
    → RRCReestablishmentComplete → bearer re-establishes on demand → traffic resumes
```

Making re-establishment actually *deliver* required both ends to rebuild fresh, SN-consistent
entities — a one-sided (gNB) reset leaves the UE's stale RX entity discarding the re-established
SN-0 PDUs (confirmed empirically: an `AmRxQueue nrRlc-am-rx-1-1 already exists` collision, then
delivery would not resume). So `handleRadioLinkFailure` now tears the link down **symmetrically**:
- locally (`releaseLink`) and on the peer via `binder_->getRrcByNodeId(nodeId)` → the peer's
  `BearerManagement::releaseLink` — mirroring handover's cross-node `deleteOldBuffers`;
- `releaseLink` tears down **both legs** (LTE-FI + NR-SO) since a bearer/HARQ can live on either
  and a gNB creates entities on the base leg regardless of the UE being NR (on a UE the deletes
  are leg-agnostic — not nodeId-filtered);
- `Ip2Nic::releaseUe` schedules a per-peer un-release self-message; on expiry the bearer
  re-establishes on demand (the existing `establishUnidirectionalDataConnection` path) when
  traffic next flows — both ends fresh ⇒ SNs re-sync ⇒ DL resumes;
- `LteMacBase::fromPhy` drops a HARQ feedback for a torn-down TX buffer gracefully (the buffer
  is gone; generalizes the pre-existing handover-only escape hatch) — needed because the
  symmetric teardown deletes the peer's HARQ while a feedback is in flight.

**Validated** (forced scenario): with `t311=1s t301=0.1s` the procedure fires with correct
timing — RLF at 0.429s, `RRCReestablishmentRequest` at 1.429s (+T311),
`RRCReestablishmentComplete` at 1.529s (+T301) — crash-free, and **DL delivery resumes** after
completion. With an earlier single-delay build, `0.5s` gave 85 UE DL deliveries (67 after the
first reconnect) versus release-to-IDLE's 18 (then none). Default (`t311=0`) is release-to-IDLE;
the clean (no-RLF) run is unchanged.

**Remaining (future work):** PDU-level RRC signaling is abstracted by the T311/T301 timers (as
Simu5G models handover) rather than sending real `RRCReestablishment*` messages. A suitable cell
is assumed available at T311 expiry (single-cell); **cell-availability-driven failure → RRC_IDLE**
(T311 expiry with no suitable cell) is represented coarsely by `t311=0` (don't attempt) rather
than modeled dynamically — a multi-cell, measurement-driven success/failure decision (kept
consistent across both ends) is the next fidelity step. On a persistently bad channel the loop
(RLF→re-establish→RLF) is realistic but noisy.
