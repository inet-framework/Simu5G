//
//                  Simu5G
//
// Authors: Andras Varga (OpenSim Ltd)
//
// This file is part of a software released under the license included in file
// "license.pdf". Please read LICENSE and README files before using it.
// The above files and the present reference are part of the software itself,
// and cannot be removed from it.
//

package simu5g.stack.rrc;

//
// RRC Bearer Management — creates and tears down PDCP, RLC and MAC
// entities for data radio bearers.
//
simple BearerManagement
{
    parameters:
        @display("i=block/control");
        @class(BearerManagement);
        string binderModule = default("binder");   // to reach a peer's BearerManagement on RLF

        // PDCP entity parameters
        int headerCompressedSize @unit(B) = default(-1B);

        // PDCP entity types
        string pdcpRxEntityModuleType = default("simu5g.stack.pdcp.LteRxPdcpEntity");
        string pdcpTxEntityModuleType = default("simu5g.stack.pdcp.LteTxPdcpEntity");
        string pdcpBypassRxEntityModuleType = default("simu5g.stack.pdcp.BypassRxPdcpEntity");
        string pdcpBypassTxEntityModuleType = default("simu5g.stack.pdcp.BypassTxPdcpEntity");

        // RLC entity types for the LTE leg (FI/concatenation wire format, TS 36.322)
        string rlcUmTxEntityModuleType = default("simu5g.stack.rlc.um.UmTxEntity");
        string rlcUmRxEntityModuleType = default("simu5g.stack.rlc.um.UmRxEntity");
        string rlcTmTxEntityModuleType = default("simu5g.stack.rlc.tm.TmTxEntity");
        string rlcTmRxEntityModuleType = default("simu5g.stack.rlc.tm.TmRxEntity");
        string rlcAmTxEntityModuleType = default("simu5g.stack.rlc.am.AmTxQueue");
        string rlcAmRxEntityModuleType = default("simu5g.stack.rlc.am.AmRxQueue");

        // RLC entity types for the NR leg (SI/SO byte-offset wire format, TS 38.322).
        // Default to the Nr* profiles so an NR-leg bearer uses NR RLC; a config may
        // point these back to the LTE entities above to keep an NR leg on LTE RLC
        // (e.g. nr/mec, whose RNI PacketFlowObserver still tracks the LTE-FI UM PDU).
        // TM is transparent and identical for both RATs, so it has no NR override.
        string nrRlcUmTxEntityModuleType = default("simu5g.stack.rlc.um.NrUmTxEntity");
        string nrRlcUmRxEntityModuleType = default("simu5g.stack.rlc.um.NrUmRxEntity");
        string nrRlcAmTxEntityModuleType = default("simu5g.stack.rlc.am.NrAmTxQueue");
        string nrRlcAmRxEntityModuleType = default("simu5g.stack.rlc.am.NrAmRxQueue");

        // Module references for accessing other stack layers
        string rlcMuxModule = default("^.^.rlcMux");
        string nrRlcMuxModule = default("^.^.nrRlcMux");
        string macModule = default("^.^.mac");
        string nrMacModule = default("^.^.nrMac");
}
