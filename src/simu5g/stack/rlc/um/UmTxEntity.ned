//
//                  Simu5G
//
// Copyright (C) 2019-2021 Giovanni Nardini, Giovanni Stea, Antonio Virdis et al. (University of Pisa)
// Copyright (C) 2022-2026 Giovanni Nardini, Giovanni Stea et al. (University of Pisa)
//
// This file is part of a software released under the license included in file
// "license.pdf". Please read LICENSE and README files before using it.
// The above files and the present reference are part of the software itself,
// and cannot be removed from it.
//


package simu5g.stack.rlc.um;

//
// Generic transmission side of the Unacknowledged Mode (UM) of the RLC layer,
// parametrized for LTE or NR via the soFraming flag (one C++ class, UmTxEntity):
//  - LTE (soFraming=false, TS 36.322): FI framing + concatenation, SN per PDU.
//  - NR  (soFraming=true,  TS 38.322): SI + byte-offset (SO) segmentation, SN per SDU.
// The NR parametrization is provided by the NrUmTxEntity profile. Select via
// BearerManagement.rlcUmTxEntityModuleType. The framing is a function of the RAT
// (per the specs above), so soFraming always tracks the bearer's RAT: BearerManagement
// binds the Nr* profile (soFraming=true) for NR bearers and the LTE entity for LTE
// bearers. It is a distinct parameter only because it is the selection mechanism, not
// because a leg may choose its framing freely. The NR-leg marker proper is a separate
// concept living on the pdcpMux (pdcpMux.isNR, read by UpperMux/Ip2Nic/LteMacEnb).
//
simple UmTxEntity
{
    parameters:
        @dynamic(true);
        @display("i=block/layer");
        bool soFraming = default(false);                 // wire format: LTE FI/concat (false) vs NR SI/SO (true)
        bool accurateRlc = default(true);               // NR-SO: TS 38.322-faithful SI/reassembly + header sizes (default on; false = legacy flat-header)
        string macModule = default("^.^.mac");
        int queueSize @unit(B) = default(2MiB);          // RLC TX entity SDU queue size (LTE mode; 0: unlimited)
        int fragmentSize @unit(B) = default(30B);        // accepted for config-compat
        int sn_FieldLength = default(10);                // UM SN field length in bits (NR mode): LTE 5/10, NR 6/12
        @signal[rlcPduCreated];

    gates:
        input in;       // SDUs from upper mux (PDCP)
        input macIn;    // SDU requests from lower mux (MAC)
        output out;     // PDUs and new-data notifications to lower mux (MAC)
}
