//
//                  Simu5G
//
// Copyright (C) 2012-2021 Giovanni Nardini, Giovanni Stea, Antonio Virdis et al. (University of Pisa)
// Copyright (C) 2022-2026 Giovanni Nardini, Giovanni Stea et al. (University of Pisa)
//
// This file is part of a software released under the license included in file
// "license.pdf". Please read LICENSE and README files before using it.
// The above files and the present reference are part of the software itself,
// and cannot be removed from it.
//
package simu5g.stack.ip2nic;

//
// Bridges the IP network layer and the cellular protocol stack, handling bidirectional packet flow.
// Extracts flow information from IP headers and attaches it as control tags for the stack.
// Supports dual connectivity by selecting between LTE and NR paths based on Type of Service field.
// In base stations, determines the destination user equipment from IP addresses.
// In split bearer mode, distributes packets alternately across LTE and NR interfaces.
//
simple Ip2Nic like INetworkLayer2CellularNic
{
    parameters:
        string nodeType;
        string binderModule = default("binder");
        string conversationalRlc @enum(TM,UM,AM,UNKNOWN_RLC_TYPE) = default("UM");
        string streamingRlc @enum(TM,UM,AM,UNKNOWN_RLC_TYPE) = default("UM");
        string interactiveRlc @enum(TM,UM,AM,UNKNOWN_RLC_TYPE) = default("UM");
        string backgroundRlc @enum(TM,UM,AM,UNKNOWN_RLC_TYPE) = default("UM");
        bool hasSdap = default(false);  // when true, SDAP handles DRB/RLC assignment; Ip2Nic skips traffic classification
        // RRC re-establishment after a radio link failure (TS 38.331 5.3.7). The released peer's
        // traffic is dropped until re-establishment completes. t311 = cell-(re)selection timer;
        // when it expires a suitable cell is assumed selected (single-cell), the
        // RRCReestablishmentRequest is sent and t301 (request -> complete) runs; on its expiry the
        // bearer re-establishes on demand and traffic resumes. t311 = 0s disables re-establishment
        // (release-to-IDLE). PDU-level RRC signaling is abstracted by these timers, as for handover.
        double t311 @unit(s) = default(0s);     // RRC re-establishment cell-selection timer (0 => release-to-IDLE)
        double t301 @unit(s) = default(0.1s);   // RRC re-establishment (request -> complete) timer
        @display("i=block/layer");
    gates:
        // connection to network layer
        input upperLayerIn;
        output upperLayerOut;

        // connection to the cellular stack
        input stackIn;
        output stackOut;
}
