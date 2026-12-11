//
//                  Simu5G
//
// Copyright (C) 2022-2026 Giovanni Nardini, Giovanni Stea et al. (University of Pisa)
//
// This file is part of a software released under the license included in file
// "license.pdf". Please read LICENSE and README files before using it.
// The above files and the present reference are part of the software itself,
// and cannot be removed from it.
//

package simu5g.stack.phy.radio;

import inet.physicallayer.wireless.common.radio.packetlevel.Radio;

//
// The radio of a cellular PHY leg: the node-side counterpart of the radio
// medium, holding the transmitter and the receiver; its antenna is the NIC's,
// which the radios of a NIC share (antennaModule). Every frame
// the PHY transmits passes through it (the PHY says where it goes), and every
// frame that arrives for the node's PHY leg enters through it. The radio's
// receiver decides the reception, against its error model, on the SINR the
// radio medium's channel model computes.
//
// A frame arrives when its transmission starts. The radio holds it until the
// transmission ends and passes it up to the PHY then, at the frame's own
// scheduling priority; a frame that takes no air time (a beacon) is passed up
// at an event of its own, at the instant it arrives.
//
module CellularRadio extends Radio
{
    parameters:
        radioMediumModule = default("radioMedium"); // The network's radio medium
        antennaModule = default("^.antenna"); // The antenna the radio transmits and receives through; the radios of a NIC share the NIC's
        antenna.typename = ""; // no antenna of this radio's own: antennaModule names the NIC's, shared by its radios
        bool insideBuilding = default(false); // Whether the radio is inside a building; its distance from the wall (uniformly in [0, 25] m) and the random term of its building penetration loss (standard normal, scaled by the study's sigma_P) are drawn once
        // INET's radio delivers and times every frame. Simu5G's channel model still
        // computes the SINR and the receiver still decides, so INET's own analog path
        // stays idle: unitDisk, with no physics and no draws of its own.
        signalAnalogRepresentation = "unitDisk";
        initialRadioMode = "off"; // the initial mode would listen before the radio is on the medium; switched on at INITSTAGE_LAST
        allowConcurrentTransmissions = true;
        allowConcurrentReceptions = true;
        transmitter.typename = "CellularTransmitter";
        receiver.typename = "CellularReceiver";
        @class(CellularRadio);
        @display("i=block/wrxtx");
}
