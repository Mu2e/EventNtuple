#include "EventNtuple/inc/CrvHitInfoReco.hh"
#include "CLHEP/Vector/ThreeVector.h"
namespace mu2e {
  CrvHitInfoReco::CrvHitInfoReco(int sectorType, float timeWindowStart, float timeWindowEnd, bool hitPosAndTimeCalculated, CLHEP::Hep3Vector hpos, float timeAvg, float timeWindowStartAdjusted, float timeWindowEndAdjusted, float PEs, std::array<float, CRVId::nLayers> PEsPerLayer, std::array<float, CRVId::nLayers * CRVId::nSidesPerBar> sidePEsPerLayer, std::array<size_t, CRVId::nSidesPerBar> sidePulses, std::array<float, CRVId::nSidesPerBar> sidePEs, std::array<float, CRVId::nSidesPerBar> sideTimes, int nCoincidenceHits, int nCoincidenceLayers, float coincidenceAngle) :
    sectorType(sectorType),
    timeStart(timeWindowStart),
    timeEnd(timeWindowEnd),
    hitPosAndTimeCalculated(hitPosAndTimeCalculated),
    pos(hpos),
    time(timeAvg),
    timeStartAdjusted(timeWindowStartAdjusted),
    timeEndAdjusted(timeWindowEndAdjusted),
    PEs(PEs),
    PEsPerLayer(PEsPerLayer),
    sidePEsPerLayer(sidePEsPerLayer),
    sidePulses(sidePulses),
    sidePEs(sidePEs),
    sideTimes(sideTimes),
    nHits(nCoincidenceHits),
    nLayers(nCoincidenceLayers),
    angle(coincidenceAngle)
  {}
}
