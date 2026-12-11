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

#ifndef STACK_PHY_MEDIUM_CELLULARRADIOMEDIUM_H_
#define STACK_PHY_MEDIUM_CELLULARRADIOMEDIUM_H_

#include <map>
#include <vector>

#include <omnetpp.h>

#include <inet/common/INETDefs.h>
#include <inet/physicallayer/wireless/common/medium/RadioMedium.h>

#include "simu5g/common/LteCommon.h"
#include "simu5g/common/RxTrace.h"
#include "simu5g/stack/phy/medium/CellularTransmission.h"
#include "simu5g/stack/phy/medium/ChannelState.h"

namespace simu5g {

using namespace omnetpp;

class AirFrame;
class IRadioEndpoint;
class ChannelModelBase;

/**
 * The radio medium of a cellular network (see the NED documentation). So far
 * it keeps the registry of the radios on the medium -- every PHY registers its
 * radio endpoint under its own MacNodeId, so a dual-stack UE's two PHYs are
 * two radios -- delivers broadcast frames to the radios in range, and keeps
 * the channel state every channel model evaluates links against.
 */
class CellularRadioMedium : public inet::physicallayer::RadioMedium
{
  public:
    // SPIKE: INET's radio registry and transmissions, next to Simu5G's
    using RadioMedium::addRadio;
    using RadioMedium::removeRadio;
    using RadioMedium::addTransmission;

  protected:
    // SPIKE: B's delivery rule, and the frame's priority on the signals
    virtual bool isPotentialReceiver(const inet::physicallayer::IRadio *receiver, const inet::physicallayer::ITransmission *transmission) const override;
    virtual inet::physicallayer::IWirelessSignal *createTransmitterSignal(const inet::physicallayer::IRadio *radio, inet::Packet *packet) override;
    virtual inet::physicallayer::IWirelessSignal *createReceiverSignal(const inet::physicallayer::ITransmission *transmission) override;

  protected:
    /** A radio that can be sent frames. */
    struct RadioModule {
        IRadioEndpoint *radio = nullptr;
        cGate *radioInGate = nullptr; // where frames sent to the radio enter its node
    };

    std::map<MacNodeId, IRadioEndpoint *> radios; // the radios with a node id
    std::vector<RadioModule> radioModules; // in the order the radios were added: the order broadcast frames are delivered in, as INET's medium sends to its radios
    double maxInterferenceDistance = 0; // the range of a broadcast
    long nextTransmissionId = 0;
    std::map<GHz, simtime_t> slotDurations; // per carrier, as first asked for
    std::map<GHz, unsigned int> carrierNumBands; // per carrier, with the slot duration
    std::map<GHz, std::vector<const CellularTransmission *>> transmissions; // per carrier, in creation order; the ones not yet over
    ChannelState::LosMap losMap; // for all carriers: whether the two ends of each channel are in line of sight
    ChannelState::ShadowFadingMap shadowingMap; // for all carriers: the last shadowing sample between the two ends of each channel
    /** A site: the cells that gave its name, which share their end of the channel. */
    struct Site {
        long id = 0;
        IRadioEndpoint *firstCell = nullptr; // the cell the others are compared with
    };
    std::map<std::string, Site> sites;
    std::map<GHz, ChannelState::JakesFadingMap> jakesFadingMaps; // per carrier: the Jakes fading paths of each link
    mutable RxTrace rxTrace; // open when recordReceptionTrace is set; written by the evaluations, also through const paths

  protected:
    virtual void initialize(int stage) override;
    virtual int numInitStages() const override { return inet::NUM_INIT_STAGES; }
    virtual void finish() override;

    /**
     * The channel model a what-if is evaluated with: the receiver's on the
     * transmission's carrier. Throws if the receiver does not operate on it.
     */
    virtual ChannelModelBase *getWhatIfChannelModel(IRadioEndpoint *receiver, const CellularTransmission& transmission) const;

    /**
     * Gives the transmission the next id and keeps it, dropping the
     * transmissions on its carrier that ended more than one of its durations
     * (a slot) before its start.
     */
    virtual void keepTransmission(CellularTransmission *transmission);

    /**
     * The length of a slot of the carrier, from the numerology of the
     * medium's channel model on it.
     */
    virtual simtime_t getSlotDuration(GHz carrierFrequency);

  public:
    virtual ~CellularRadioMedium();

    /** The reception trace, written only when the recordReceptionTrace parameter is set. */
    RxTrace& getRxTrace() const { return rxTrace; }

    /**
     * The channel model of the given carrier for the radios of the given RAT:
     * the one every radio of that RAT on that carrier evaluates links with.
     * nullptr if the network has no such carrier.
     */
    virtual ChannelModelBase *getChannelModel(GHz carrierFrequency, bool isNr) const;

    /**
     * What the receiver would receive of a transmission that is not on the
     * medium (a what-if: a cell's broadcast during cell selection, a CQI): the
     * transmission starts at its start time from its start position, and
     * arrives where the receiver is now. Evaluated by the channel model of the
     * receiver's RAT on the transmission's carrier; the received power per
     * band, in dBm, or the SINR per band, in dB.
     */
    virtual std::vector<double> computeRsrp(IRadioEndpoint *receiver, const CellularTransmission& transmission);
    virtual std::vector<double> computeSinr(IRadioEndpoint *receiver, const CellularTransmission& transmission);

    /**
     * The power per band, in dBm, with which a frame received at the receiver
     * arrived (see ChannelModelBase::computeReceptionRsrp()): a real reception,
     * at the receiver's position as the frame began to arrive. Evaluated by
     * the channel model of the receiver's RAT on the frame's carrier.
     */
    virtual std::vector<double> computeReceptionRsrp(IRadioEndpoint *receiver, AirFrame *frame);

    /**
     * Adds a radio under the node id of its PHY. A radio registered with
     * NODEID_NONE is on the medium, but cannot be looked up. If radioModule is
     * given, broadcast frames are sent to its radioIn gate (entering at the
     * node). Throws if the id is taken.
     */
    virtual void addRadio(MacNodeId nodeId, IRadioEndpoint *radio, cModule *radioModule = nullptr);

    /** Removes the radio. Throws if it is not on the medium. */
    virtual void removeRadio(IRadioEndpoint *radio);

    /** The radio of the given node id, or nullptr if none is registered. */
    virtual IRadioEndpoint *findRadio(MacNodeId nodeId) const;

    /** The radio of the given node id. Throws if none is registered. */
    virtual IRadioEndpoint *getRadio(MacNodeId nodeId) const;

    /**
     * Sends a copy of the frame to every other radio closer to the sender than
     * the broadcast range, in the order they were added, with no
     * propagation delay and the given duration; deletes the original. Called
     * by the sending radio module, which sends the copies.
     */
    virtual void sendToNeighbors(IRadioEndpoint *sender, cSimpleModule *sendingModule, AirFrame *frame, simtime_t duration);

    /**
     * Adds a transmission, giving it the next id; the medium owns it. The
     * transmissions on the same carrier that ended more than one of its
     * durations (a slot) before its start are dropped. Every other radio's
     * position is read, as the transmission starts.
     */
    virtual void addTransmission(CellularTransmission *transmission);

    /**
     * Adds a transmission that stands for no frame -- the occupation of an
     * external or a background cell, or of a background UE, in a slot -- as
     * addTransmission() does, but reads no radio's position: it is no
     * transmission on INET's medium, only one the interference counts.
     */
    virtual void addPhantomTransmission(CellularTransmission *transmission);

    /**
     * The data transmissions on the carrier that overlap the interval [from,
     * to) -- a slot: data frames, and the allocations of background UEs -- in
     * creation order. The interval ends now or at most a slot ago.
     */
    virtual std::vector<const CellularTransmission *> getDataTransmissionsDuring(GHz carrierFrequency, simtime_t from, simtime_t to) const;

    /**
     * The uplink transmissions on the carrier that overlap the interval: data
     * frames sent in UL or on the sidelink, and the UL allocations of
     * background UEs, in creation order. The interval is as for
     * getDataTransmissionsDuring().
     */
    virtual std::vector<const CellularTransmission *> getUplinkTransmissionsDuring(GHz carrierFrequency, simtime_t from, simtime_t to) const;

    /**
     * Makes a cell one of the cells of the named site, and returns the name
     * of the end of the channel they share (see
     * IRadioEndpoint::getChannelEndId()). The cells of a site share one LOS
     * state and one shadowing realization towards a UE, drawn for one place
     * and one scenario: a cell whose antenna is farther than 1 m from the
     * site's first cell's, in height too, or that differs from it in scenario,
     * building height, street width or clutter, is an error.
     */
    virtual long joinSite(const char *site, IRadioEndpoint *cell);

    /**
     * Whether the two ends of each channel are in line of sight, and where
     * they were when that was decided: one state per pair of ends, the same on
     * every carrier, shared by every channel model evaluating a link between
     * them. The reference stays valid for the lifetime of the medium.
     * Entries are never removed: an end's name is not reused, so the state of
     * one that has left is simply never looked up again.
     */
    virtual ChannelState::LosMap& getLosMap();

    /**
     * The last shadowing sample between the two ends of each channel, with
     * when and where it was drawn: one per pair of ends, the same on every
     * carrier. Kept as getLosMap().
     */
    virtual ChannelState::ShadowFadingMap& getShadowingMap();

    /**
     * The Jakes fading paths of each link on the carrier, every band's, by
     * the link's two radios: one realization per link and carrier, shared by
     * every channel model evaluating it. Created empty on first use; kept as
     * getLosMap().
     */
    virtual ChannelState::JakesFadingMap& getJakesFadingMap(GHz carrierFrequency);
};

} // namespace simu5g

#endif
