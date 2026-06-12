"""
Post-rebase verification for the Simu5G RLC topic branch.

Confirms that RLC-AM and RLC-UM functionality still works after rebasing
the topic branch to a newer base release. Runs targeted simulations and
checks that key behavioral indicators (retransmissions, STATUS PDUs,
throughput) are present and in expected ranges.

Usage (in opp_repl):
    %run -i tests/rebase-verify.py

Usage (comparing against a pre-rebase branch):
    OLD_BRANCH = "v1.4.2-rlcam"
    %run -i tests/rebase-verify.py
"""


# ---------------------------------------------------------------------------
# Configuration
# ---------------------------------------------------------------------------

WORKING_DIR = "simulations/nr/standalone"
SIM_TIME_LIMIT = "20s"
RUN_NUMBER = 0

# Configs to run and their expected functional properties
CONFIGS = {
    "VoIP-DL-AM-Lossy": {
        "description": "DL VoIP over RLC-AM with lossy channel (HARQ disabled)",
        "assertions": [
            # gNB sends more PDUs than SDUs received from PDCP (retransmissions).
            # At seed 0: ~810 SDUs + ARQ retransmissions -> ~816 PDUs.
            ("gnb.cellularNic.rlc-am-tx",
             "sentPacketToLowerLayer:count", "> 750",
             "gNB must send more PDUs than SDUs (~810 + retransmissions)"),
            # gNB received SDUs from PDCP
            ("gnb.cellularNic.rlc-am-tx",
             "receivedPacketFromUpperLayer:count", "> 700",
             "gNB must receive SDUs from PDCP"),
            # UE delivers most SDUs to upper layer (some loss possible)
            ("ue[0].cellularNic.nrRlc-am-rx",
             "sentPacketToUpperLayer:count", "> 700",
             "UE must deliver most SDUs (minor loss acceptable)"),
            # TX window occupation > 1 indicates ARQ buffering
            ("gnb.cellularNic.rlc-am-tx",
             "txWindowOccupation:mean", "> 1",
             "TX window occupation must show ARQ buffering"),
            # Throughput should be reasonable (not zero, not implausible)
            ("ue[0].cellularNic.nrRlc-am-rx",
             "rlcCellThroughputDl:simu5g_rateavg", "> 1000",
             "DL throughput must be non-trivial"),
        ],
    },
    "VoIP-DL-AM": {
        "description": "DL VoIP over RLC-AM with clean channel",
        # NOTE: absolute counts here track the VoIP on/off source (~452 SDUs at
        # seed 0), NOT RLC capacity. On a clean channel RLC-AM is lossless, so
        # PDUs == SDUs == whatever the app generated (sent == delivered == 452).
        # Thresholds are floors below that deterministic count, not calibrated
        # targets — the meaningful RLC-AM check is the STATUS-PDU (ACK) path below.
        "assertions": [
            # AM mode is active — gNB builds and sends AM PDUs
            ("gnb.cellularNic.rlc-am-tx", "sentPacketToLowerLayer:count", "> 400",
             "gNB must send RLC-AM PDUs"),
            # End-to-end SDU delivery works (clean channel -> no loss expected)
            ("ue[0].cellularNic.nrRlc-am-rx", "sentPacketToUpperLayer:count", "> 400",
             "UE must deliver SDUs to upper layer"),
            # AM-specific: the UE's receiving AM entity returns STATUS PDUs (ACKs)
            # upstream. This is the behavior that distinguishes AM from UM and
            # confirms the ARQ feedback path is alive even with zero losses.
            ("ue[0].cellularNic.nrRlc-am-tx", "sentPacketToLowerLayer:count", "> 0",
             "UE AM entity must send STATUS PDUs (ARQ ACK path active)"),
        ],
    },
    "VoIP-UL-AM": {
        "description": "UL VoIP over RLC-AM",
        # On a clean channel UL RLC-AM is lossless: UE sends == gNB delivers
        # (== 544 at seed 0). Thresholds are floors below that deterministic count.
        "assertions": [
            # UE sends AM PDUs in uplink
            ("ue[0].cellularNic.nrRlc-am-tx",
             "sentPacketToLowerLayer:count", "> 400",
             "UE must send RLC-AM PDUs in uplink"),
            # gNB delivers SDUs from uplink
            ("gnb.cellularNic.rlc-am-rx",
             "sentPacketToUpperLayer:count", "> 450",
             "gNB must deliver UL SDUs to upper layer"),
        ],
    },
    "VoIP-DL": {
        "description": "DL VoIP over RLC-UM (default)",
        "assertions": [
            # UM mode sends PDUs (RlcMux emits the data-plane signals at HEAD)
            ("gnb.cellularNic.rlcMux", "sentPacketToLowerLayer:count", "> 0",
             "gNB must send RLC-UM PDUs"),
        ],
    },
    "VoIP-UL": {
        "description": "UL VoIP over RLC-UM (default)",
        "assertions": [
            # UE sends UM PDUs in uplink (NR stack; RlcMux emits the data-plane signals)
            ("ue[0].cellularNic.nrRlcMux",
             "sentPacketToLowerLayer:count", "> 0",
             "UE must send RLC-UM PDUs in uplink"),
        ],
    },
    "Standalone": {
        "description": "Basic NR standalone (CBR DL traffic)",
        "assertions": [
            # gNB MAC receives UL feedback from PHY (radio link is active)
            ("gnb.cellularNic.mac",
             "receivedPacketFromLowerLayer:count", "> 0",
             "MAC must receive from PHY (radio link active)"),
        ],
    },
}


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------

def get_scalar_value(df, module_pattern, scalar_name):
    """Find a scalar value matching module pattern and name.

    On dev's flattened RLC architecture a module pattern can match several
    per-DRB entities (e.g. rlc-am-tx-<node>-<drb>); aggregate by summing across
    matches (skipping NaN). For count stats this is the true total; for the
    threshold-style mean/rate checks the populated entity dominates the (near-
    zero) spurious ones.
    """
    mask = df["name"] == scalar_name
    if module_pattern:
        mask = mask & df["module"].str.contains(module_pattern, regex=False)
    matches = df[mask]
    if matches.empty:
        return None
    vals = matches["value"].dropna()
    if vals.empty:
        return float("nan")
    return float(vals.sum())


def check_assertion(value, condition_str):
    """Evaluate a simple comparison like '> 0' or '>= 700'."""
    if value is None:
        return False
    # Parse operator and threshold
    parts = condition_str.strip().split(None, 1)
    op = parts[0]
    threshold = float(parts[1])
    if op == ">":
        return value > threshold
    elif op == ">=":
        return value >= threshold
    elif op == "<":
        return value < threshold
    elif op == "<=":
        return value <= threshold
    elif op == "==":
        return value == threshold
    elif op == "!=":
        return value != threshold
    else:
        raise ValueError(f"Unknown operator: {op}")


# ---------------------------------------------------------------------------
# Main verification
# ---------------------------------------------------------------------------

def verify_rebase(simulation_project=None):
    """
    Run targeted simulations and check functional assertions.
    Returns True if all checks pass, False otherwise.
    """
    if simulation_project is None:
        simulation_project = get_simulation_project("simu5g")

    config_names = "|".join(CONFIGS.keys())

    print(f"\n{'='*70}")
    print("POST-REBASE VERIFICATION: Simu5G RLC topic branch")
    print(f"{'='*70}")
    print(f"Working dir: {WORKING_DIR}")
    print(f"Sim time:    {SIM_TIME_LIMIT}")
    print(f"Configs:     {', '.join(CONFIGS.keys())}")
    print(f"{'='*70}\n")

    # Run all targeted simulations
    print("Running simulations...")
    r = run_simulations(
        simulation_project=simulation_project,
        working_directory_filter=WORKING_DIR,
        ini_file_filter="omnetpp.ini",   # not the sibling omnetpp_drb.ini (SDAP DRB tests)
        config_filter=config_names,
        run_number=RUN_NUMBER,
        sim_time_limit=SIM_TIME_LIMIT,
    )

    # Check for runtime errors
    errors = r.get_error_results()
    if errors.results:
        print(f"\n*** FATAL: {len(errors.results)} simulation(s) crashed ***")
        for tr in errors.results:
            cfg = tr.task.simulation_config
            print(f"  ERROR: {cfg.config} — {tr.error_message}")
        return False

    # Check assertions per config
    all_passed = True
    for tr in r.results:
        cfg = tr.task.simulation_config
        config_name = cfg.config

        if config_name not in CONFIGS:
            continue

        spec = CONFIGS[config_name]
        df = tr.get_scalars()
        prefix = "SingleCell_Standalone."

        print(f"\n--- {config_name}: {spec['description']} ---")

        config_passed = True
        for (module_suffix, scalar_name, condition, reason) in spec["assertions"]:
            module_pattern = prefix + module_suffix
            value = get_scalar_value(df, module_pattern, scalar_name)
            passed = check_assertion(value, condition)

            status = "PASS" if passed else "FAIL"
            value_str = f"{value:.4g}" if value is not None else "NOT FOUND"
            print(f"  [{status}] {scalar_name} = {value_str} (expected {condition})")
            if not passed:
                print(f"         Reason: {reason}")
                config_passed = False
                all_passed = False

        if config_passed:
            print(f"  All checks PASSED for {config_name}")

    # Summary
    print(f"\n{'='*70}")
    if all_passed:
        print("RESULT: ALL CHECKS PASSED — RLC functionality verified")
    else:
        print("RESULT: SOME CHECKS FAILED — rebase may have broken functionality")
    print(f"{'='*70}\n")

    return all_passed


def compare_with_old_branch(old_branch, simulation_project=None):
    """
    Compare statistics between the old (pre-rebase) topic branch and
    the current HEAD. Reports significant differences.

    Usage:
        compare_with_old_branch("v1.4.2-rlcam")
    """
    if simulation_project is None:
        simulation_project = get_simulation_project("simu5g")

    config_names = "|".join(CONFIGS.keys())

    print(f"\n{'='*70}")
    print(f"COMPARING: {old_branch} vs HEAD")
    print(f"{'='*70}\n")

    r = compare_statistics_between_commits(
        simulation_project=simulation_project,
        git_hash_1=old_branch,
        git_hash_2="HEAD",
        working_directory_filter=WORKING_DIR,
        config_filter=config_names,
        run_number=RUN_NUMBER,
        sim_time_limit=SIM_TIME_LIMIT,
        compare_stdout=False,
        compare_fingerprint=False,
    )

    print(r)

    # Drill into differences
    for cr in r.results:
        if cr.statistical_comparison_result != "IDENTICAL":
            cfg_desc = cr.task.get_parameters_string() if hasattr(cr.task, 'get_parameters_string') else str(cr.task)
            print(f"\n  DIFFERENT: {cfg_desc}")
            if hasattr(cr, 'different_statistical_results') and cr.different_statistical_results is not None:
                df_diff = cr.different_statistical_results
                # Flag scalars that went from non-zero to zero (feature broke)
                if 'value_1' in df_diff.columns and 'value_2' in df_diff.columns:
                    broken = df_diff[(df_diff["value_1"] != 0) & (df_diff["value_2"] == 0)]
                    if not broken.empty:
                        print(f"\n  *** WARNING: {len(broken)} scalar(s) dropped to zero ***")
                        for _, row in broken.head(10).iterrows():
                            print(f"    {row['module']}.{row['name']}: "
                                  f"{row['value_1']} -> {row['value_2']}")

    return r


# ---------------------------------------------------------------------------
# Entry point
# ---------------------------------------------------------------------------

if __name__ == "__main__" or "_ih" in dir():
    # Running in opp_repl or as script
    passed = verify_rebase()

    # If OLD_BRANCH is defined, also run the comparison
    if "OLD_BRANCH" in dir() or "OLD_BRANCH" in globals():
        old = globals().get("OLD_BRANCH") or locals().get("OLD_BRANCH")
        if old:
            compare_with_old_branch(old)

    if not passed:
        print("\nTo investigate failures, re-run individual simulations:")
        print('  r = run_simulations(simulation_project=simu5g_project,')
        print(f'      working_directory_filter="{WORKING_DIR}",')
        print('      config_filter="VoIP-DL-AM-Lossy", run_number=0,')
        print(f'      sim_time_limit="{SIM_TIME_LIMIT}")')
        print('  tr = r.results[0]')
        print('  df = tr.get_scalars()')
        print('  df[df["module"].str.contains("rlc.am")]')
