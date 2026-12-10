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

#include <iostream>
#include "simu5g/stack/phy/feedback/LteFeedback.h"

namespace simu5g {

using namespace omnetpp;


void LteFeedback::reset() {
    wideBandCqi_.clear();
    perBandCqi_.clear();
    preferredCqi_.clear();
    preferredBands_.clear();

    status_ = EMPTY;
    periodicFeedback_ = true;
    txMode_ = SINGLE_ANTENNA_PORT0;
    remoteAntennaId_ = MACRO;
}

void LteFeedback::print(MacCellId cellId, MacNodeId nodeId, Direction dir,
        const char *s) const {
    EV << s << "         LteFeedback\n";
    EV << s << " CellId: " << cellId << "\n";
    EV << s << " NodeId: " << nodeId << "\n";
    EV << s << " Antenna: " << dasToA(getAntennaId()) << "\n";
    EV << s << " Direction: " << dirToA(dir) << "\n";
    EV << s << " -------------------------\n";
    EV << s << " TxMode: " << txModeToA(getTxMode()) << "\n";
    EV << s << " Type: "
       << (isPeriodicFeedback() ? "PERIODIC" : "APERIODIC") << "\n";
    EV << s << " -------------------------\n";

    if (isEmptyFeedback()) {
        EV << s << " EMPTY!\n";
    }

    if (hasRankIndicator())
        EV << s << " RI = " << getRankIndicator() << "\n";

    if (hasPreferredCqi()) {
        CqiVector cqi = getPreferredCqi();
        unsigned int codewords = cqi.size();
        for (Codeword cw = 0; cw < codewords; ++cw)
            EV << s << " Preferred CQI[" << cw << "] = "
               << cqi.at(cw) << "\n";
    }

    if (hasWbCqi()) {
        CqiVector cqi = getWbCqi();
        unsigned int codewords = cqi.size();
        for (Codeword cw = 0; cw < codewords; ++cw)
            EV << s << " Wideband CQI[" << cw << "] = "
               << cqi.at(cw) << "\n";
    }

    if (hasBandCqi()) {
        std::vector<CqiVector> cqi = getBandCqi();
        unsigned int codewords = cqi.size();
        for (Codeword cw = 0; cw < codewords; ++cw) {
            EV << s << " Band CQI[" << cw << "] = {";
            unsigned int bands = cqi[cw].size();
            if (bands > 0) {
                EV << cqi[cw].at(0);
                for (Band b = 1; b < bands; ++b)
                    EV << ", " << cqi[cw].at(b);
            }
            EV << "}\n";
        }
    }


    if (hasPreferredCqi()) {
        BandSet band = getPreferredBands();
        EV << s << " Preferred Bands = {";
        const char *sep = "";
        for (const auto& b : band) {
            EV << sep << b;
            sep = ", ";
        }
        EV << "}\n";
    }
}


} //namespace
