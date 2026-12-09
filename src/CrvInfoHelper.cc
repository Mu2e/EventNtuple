#include "EventNtuple/inc/CrvInfoHelper.hh"

#include "Offline/CosmicRayShieldGeom/inc/CosmicRayShield.hh"
#include "Offline/CRVConditions/inc/CRVDigitizationPeriod.hh"
#include "Offline/GeometryService/inc/DetectorSystem.hh"
#include "Offline/GeometryService/inc/GeomHandle.hh"
#include "Offline/GeometryService/inc/GeometryService.hh"
#include "Offline/MCDataProducts/inc/CrvCoincidenceClusterMC.hh"
#include "Offline/MCDataProducts/inc/CrvDigiMC.hh"
#include "Offline/MCDataProducts/inc/CrvStep.hh"
#include "Offline/MCDataProducts/inc/MCTrajectory.hh"
#include "Offline/MCDataProducts/inc/MCRelationship.hh"
#include "Offline/RecoDataProducts/inc/CrvCoincidenceCluster.hh"
#include "Offline/RecoDataProducts/inc/CrvDigi.hh"
#include "Offline/RecoDataProducts/inc/CrvRecoPulse.hh"
#include "Offline/DataProducts/inc/PDGCode.hh"
#include "art/Framework/Principal/Handle.h"
#include "cetlib_except/exception.h"
#include "messagefacility/MessageLogger/MessageLogger.h"
#include "Offline/CRVResponse/inc/CrvMCHelper.hh"
#include "Offline/CRVReco/inc/CrvHelper.hh"
#include "Offline/GeometryService/inc/DetectorSystem.hh"

namespace mu2e
{
  void CrvInfoHelper::FillCrvHitInfoCollections(
      art::Handle<CrvCoincidenceClusterCollection> const& crvCoincidences,
      art::Handle<CrvCoincidenceClusterMCCollection> const& crvCoincidencesMC,
      art::Handle<CrvRecoPulseCollection> const& crvRecoPulses,
      art::Handle<CrvStepCollection> const& crvSteps,
      art::Handle<MCTrajectoryCollection> const& mcTrajectories,
      CrvHitInfoRecoCollection &recoInfo, CrvHitInfoMCCollection &MCInfo,
      CrvSummaryReco &recoSummary, CrvSummaryMC &MCSummary,
      std::vector<CrvPlaneInfoMCCollection> &MCInfoPlanes,
      const std::vector<double> &crvPlaneCoords,
      const std::vector<int> &crvPlaneAxes,
      art::Handle<PrimaryParticle> const& primary) {
    GeomHandle<CosmicRayShield> CRS;
    GeomHandle<DetectorSystem> tdet;

    if(!crvCoincidences.isValid()) return;
    size_t nClusters=crvCoincidences->size();
    for(size_t i=0; i<nClusters; i++)
    {
      const CrvCoincidenceCluster &cluster = crvCoincidences->at(i);
      const std::vector<art::Ptr<CrvRecoPulse> > coincRecoPulses_ = cluster.GetCrvRecoPulses(); // Get the reco pulses from the coincidence
      // Initialize PEs per layer
      std::array<float, CRVId::nLayers> PEsPerLayer_ = {0.};
      // Initialize PEs per layer per side
      std::array<float, CRVId::nLayers * CRVId::nSidesPerBar> sidePEsPerLayer_ = {0.};
      // Convert doubles to floats in side times
      std::array<float,CRVId::nSidesPerBar> sideTimes_ = {static_cast<float>(cluster.GetSideTimes()[0]), static_cast<float>(cluster.GetSideTimes()[1])};
      for(size_t j=0; j<coincRecoPulses_.size(); j++) // Loop through the pulses
      {
        // Get PEs associated with this reco pulse
        float PEs = coincRecoPulses_.at(j)->GetPEs();
        // Get layer number from the bar index associated with this reco pulse
        const CRSScintillatorBarIndex &crvBarIndex = coincRecoPulses_.at(j)->GetScintillatorBarIndex();
        int sectorNumber  = -1;
        int moduleNumber  = -1;
        int layerNumber   = -1;
        int counterNumber = -1;
        CrvHelper::GetCrvCounterInfo(CRS, crvBarIndex, sectorNumber, moduleNumber, layerNumber, counterNumber);
        // Get the side number
        // The negative side has SiPM indices 0 and 2, the postive side has indices 1 and 3.
        // zero/one index indicates negative/positive; negative/positive indicates direction wrt the axis in the coordinate system.
        int side = coincRecoPulses_.at(j)->GetSiPMNumber() % CRVId::nSidesPerBar;
        // Sum PEs for this coincidence, indexed by layer number
        PEsPerLayer_[layerNumber] += PEs;
        // Sum PEs for this coincidence, indexed by layer number and side number
        int layerSideIndex = layerNumber * CRVId::nSidesPerBar + side; // Indices for a flattened 2D matrix: layers (rows), sides (columns)
        sidePEsPerLayer_[layerSideIndex] += PEs;
      }

      //fill the Reco collection
      recoInfo.emplace_back(
          cluster.GetCrvSectorType(),
          cluster.GetStartTime(), cluster.GetEndTime(),
          cluster.HitPosAndTimeCalculated(),
          tdet->toDetector(cluster.GetAvgHitPos()),
          cluster.GetAvgHitTime(),
          cluster.GetStartTimeAdjusted(), cluster.GetEndTimeAdjusted(),
          cluster.GetPEs(),
          PEsPerLayer_, // PEsPerLayer array is not a member of the mu2e::CrvCoincidenceCluster class
          sidePEsPerLayer_, // ""
          cluster.GetSideHits(),
          cluster.GetSidePEs(),
          sideTimes_,
          cluster.GetCrvRecoPulses().size(),
          cluster.GetLayers().size(),
          cluster.GetSlope());
    }

    if(!crvRecoPulses.isValid()) return;
    size_t nRecoPulses=crvRecoPulses->size();
    recoSummary.totalPEs=0;
    std::set<CRSScintillatorBarIndex> counters;
    for(size_t i=0; i<nRecoPulses; i++)
    {
      recoSummary.totalPEs+=crvRecoPulses->at(i).GetPEs();
      counters.insert(crvRecoPulses->at(i).GetScintillatorBarIndex());
    }
    recoSummary.nHitCounters=counters.size();


    //fill the MC collection
    if(crvCoincidencesMC.isValid())
    {
      size_t nClustersMC=crvCoincidencesMC->size();
      if(nClusters!=nClustersMC) throw cet::exception("CrvInfoHelper") << "The number of MC and reco CRV coincidence clusters does not match: " << nClusters << " reco vs " << nClustersMC << " MC\n";
      for(size_t i=0; i<nClustersMC; i++)
      {
        const CrvCoincidenceClusterMC &clusterMC = crvCoincidencesMC->at(i);
        if(clusterMC.HasMCInfo())
        {
          const art::Ptr<SimParticle> &simParticle = clusterMC.GetMostLikelySimParticle();
          if(!simParticle.isNonnull()) { MCInfo.emplace_back(); continue; }
          const art::Ptr<SimParticle> &primaryParticle = FindPrimaryParticle(simParticle);
          const art::Ptr<SimParticle> &parentParticle  = FindParentParticle(simParticle);
          const art::Ptr<SimParticle> &gparentParticle = FindGParentParticle(simParticle);
          if(!primaryParticle.isNonnull() || !parentParticle.isNonnull() || !gparentParticle.isNonnull()) {
            MCInfo.emplace_back();
            continue;
          }
          MCInfo.emplace_back(
              true,
              simParticle->pdgId(),
              primaryParticle->pdgId(),
              primaryParticle->startMomentum().e() - primaryParticle->startMomentum().m(),
              tdet->toDetector(primaryParticle->startPosition()),
              parentParticle->pdgId(),
              parentParticle->startMomentum().e()  - parentParticle->startMomentum().m(),
              tdet->toDetector(parentParticle->startPosition()),
              gparentParticle->pdgId(),
              gparentParticle->startMomentum().e() - gparentParticle->startMomentum().m(),
              tdet->toDetector(gparentParticle->startPosition()),
              tdet->toDetector(clusterMC.GetAvgHitPos()),
              clusterMC.GetAvgHitTime(),
              clusterMC.GetTotalEnergyDeposited());
        }
        else MCInfo.emplace_back();
      }
    }

    MCSummary = CrvSummaryMC();
    if(crvSteps.isValid())
    {
      size_t nSteps=crvSteps->size();
      MCSummary.totalEnergyDeposited=0;
      std::set<CRSScintillatorBarIndex> counters;
      double totalStep[] = {0, 0, 0, 0};
      for(size_t i=0; i<nSteps; i++){
        MCSummary.totalEnergyDeposited+=crvSteps->at(i).visibleEDep();
        counters.insert(crvSteps->at(i).barIndex());
        const CRSScintillatorBarId &CRVCounterId = CRS->getBar(crvSteps->at(i).barIndex()).id();
        int layer = CRVCounterId.getLayerNumber();
        const auto& simParticle = crvSteps->at(i).simParticle();
        if(simParticle.isNonnull()) {
          int pdgId = simParticle->pdgId();
          if(abs(pdgId)==PDGCode::mu_minus)
            totalStep[layer] = totalStep[layer] + crvSteps->at(i).pathLength();

          // Save info from the first step in the CRV
          if(i==0){
            CLHEP::Hep3Vector CrvPos = crvSteps->at(i).startPosition();
            MCSummary.pos = XYZVectorF(tdet->toDetector(CrvPos));
            int sectorNumber = CRVCounterId.getShieldNumber();
            MCSummary.sectorNumber = sectorNumber;
            MCSummary.sectorType = CRS->getCRSScintillatorShield(sectorNumber).getSectorType();
            MCSummary.pdgId = pdgId;
          }
        }
      }

      MCSummary.nHitCounters=counters.size();
      MCSummary.minPathLayer=*std::min_element(totalStep,totalStep+4);
      MCSummary.maxPathLayer=*std::max_element(totalStep,totalStep+4);
    }

    //locate points where the cosmic MC trajectories cross each configured xz plane
    if(mcTrajectories.isValid() && primary.isValid() && !crvPlaneCoords.empty())
    {
      if(primary->primarySimParticles().empty()) return;
      auto bestprimarysp = primary->primarySimParticles().front();
      for(auto trajectoryIter=mcTrajectories->begin(); trajectoryIter!=mcTrajectories->end(); trajectoryIter++)
      {
        const art::Ptr<SimParticle> &trajectorySimParticle = trajectoryIter->first;

        // We want to store the MC-truth information for the cosmic primary that crossed the plane
        //
        // Sometimes we have e.g. a neutron that undergoes a neutronInelasic process and "produces" a neutron
        // that crosses the plane.In this case, the primary particle neutron and the "daughter" neutron
        // are not the same SimParticle but here we still want to record the information of the "daughter" neutron
        MCRelationship rel(trajectorySimParticle, bestprimarysp);
        if(rel != MCRelationship::same && trajectorySimParticle->pdgId() != bestprimarysp->pdgId()) { continue; }

        const art::Ptr<SimParticle> &trajectoryPrimaryParticle = FindPrimaryParticle(trajectorySimParticle);
        if(!trajectoryPrimaryParticle->genParticle()) continue;
        GenId genId = trajectoryPrimaryParticle->genParticle()->generatorId();
        if(genId.isCosmic())
        {
          const std::vector<MCTrajectoryPoint> &points = trajectoryIter->second.points();
          if(points.size()<1) continue;
          CLHEP::Hep3Vector previousPos=points[0].pos();
          for(size_t i=1; i<points.size(); i++)
          {
            CLHEP::Hep3Vector pos=points[i].pos();
            for(size_t k=0; k<crvPlaneCoords.size(); k++)
            {
              int axis = crvPlaneAxes[k];  // 0=x (L/R sides), 1=y (top), 2=z; resolved from geometry, same size as crvPlaneCoords
              double planeC=crvPlaneCoords[k];
              double prevC = (axis==0) ? previousPos.x() : (axis==2) ? previousPos.z() : previousPos.y();
              double curC  = (axis==0) ? pos.x()         : (axis==2) ? pos.z()         : pos.y();
              if((prevC>planeC && curC<=planeC) || (prevC<planeC && curC>=planeC))
              {
                double fraction=(planeC-curC)/(prevC-curC);
                CLHEP::Hep3Vector planePos=fraction*(previousPos-pos)+pos;
                CLHEP::Hep3Vector planeDir=(pos-previousPos).unit();
                double planeTime=fraction*(points[i-1].t()-points[i].t())+points[i].t();
                double planeKineticEnergy=fraction*(points[i-1].kineticEnergy()-points[i].kineticEnergy())+points[i].kineticEnergy();
                MCInfoPlanes[k].emplace_back(trajectorySimParticle->pdgId(),
                    trajectoryPrimaryParticle->pdgId(),
                    trajectoryPrimaryParticle->startMomentum().e(),
                    tdet->toDetector(trajectoryPrimaryParticle->startPosition()),
                    tdet->toDetector(planePos),
                    planeDir,
                    planeTime,
                    planeKineticEnergy,
                    0);  //unused
              }
            }
            previousPos=pos;
          }
        }
      }
    }

  }//FillCrvInfoStructure

  void CrvInfoHelper::FillCrvPulseHitIndices(
      art::Handle<CrvCoincidenceClusterCollection> const& crvCoincidences,
      art::Handle<CrvRecoPulseCollection> const& crvRecoPulses,
      std::vector<int> &pulseHitIndices) {
    pulseHitIndices.clear();
    if(!crvRecoPulses.isValid()) return;
    pulseHitIndices.assign(crvRecoPulses->size(), -1);

    // no coincidences leaves every crvHitIndex at -1, which reads as "nothing clustered"
    if(!crvCoincidences.isValid())
    {
      mf::LogWarning("EventNtuple")
        << "No valid CrvCoincidenceClusterCollection: every crvpulses.crvHitIndex will be -1, "
        << "so every pulse will look unclustered. Check crv.coincidencesTag.";
      return;
    }

    for(size_t hitIndex=0; hitIndex<crvCoincidences->size(); ++hitIndex)
    {
      const int hitIndexInt = static_cast<int>(hitIndex);
      const CrvCoincidenceCluster &cluster = crvCoincidences->at(hitIndex);
      for(const auto &crvRecoPulse : cluster.GetCrvRecoPulses())
      {
        if(!crvRecoPulse) continue;

        // key() only indexes the collection the Ptr was made against; the checks below cannot
        // catch a mismatched (e.g. SelectReco-compressed) collection, since its keys stay in range
        if(crvRecoPulse.id() != crvRecoPulses.id())
        {
          throw cet::exception("EventNtuple")
            << "CRV coincidence clusters and CrvRecoPulses come from different collections: "
            << "the cluster's art::Ptr<CrvRecoPulse> has ProductID " << crvRecoPulse.id()
            << " but the CrvRecoPulse collection being indexed has ProductID "
            << crvRecoPulses.id() << ". Set crv.coincidencesTag and crv.recoPulsesTag to the same "
            << "producer (note crv.keepUnclusteredPulses only works with the finder's own "
            << "uncompressed CrvRecoPulses, so the coincidences must come from the finder too).\n";
        }

        const size_t pulseIndex = crvRecoPulse.key();
        if(pulseIndex >= pulseHitIndices.size())
        {
          throw cet::exception("EventNtuple")
            << "CRV coincidence cluster " << hitIndex
            << " references CrvRecoPulse index " << pulseIndex
            << ", but the CrvRecoPulse collection has size " << pulseHitIndices.size() << "\n";
        }

        if(pulseHitIndices[pulseIndex] >= 0)
        {
          throw cet::exception("EventNtuple")
            << "CrvRecoPulse index " << pulseIndex
            << " is assigned to multiple CRV coincidence clusters ("
            << pulseHitIndices[pulseIndex] << " and " << hitIndexInt << ")\n";
        }

        pulseHitIndices[pulseIndex] = hitIndexInt;
      }
    }
  }

  void CrvInfoHelper::FillCrvPulseInfoCollections (
      art::Handle<CrvRecoPulseCollection> const& crvRecoPulses,
      art::Handle<CrvDigiMCCollection> const& crvDigiMCs,
      art::Handle<EventWindowMarker> const& ewmh,
      const std::vector<int> &pulseHitIndices,
      bool keepUnclusteredPulses,
      CrvPulseInfoRecoCollection &recoInfo, CrvHitInfoMCCollection &MCInfo){
    GeomHandle<DetectorSystem> tdet;

    if(!crvRecoPulses.isValid()) return;

    GeomHandle<CosmicRayShield> CRS;

    // Loop through all reco pulses
    for(size_t recoPulseIndex=0; recoPulseIndex<crvRecoPulses->size(); recoPulseIndex++)
    {
      const art::Ptr<CrvRecoPulse> crvRecoPulse(crvRecoPulses, recoPulseIndex);
      const int crvHitIndex = recoPulseIndex < pulseHitIndices.size() ? pulseHitIndices.at(recoPulseIndex) : -1;
      if(crvHitIndex < 0 && !keepUnclusteredPulses) continue;

      //get information about the counter
      const CRSScintillatorBarIndex &barIndex = crvRecoPulse->GetScintillatorBarIndex();
      int sectorNumber  = -1;
      int moduleNumber  = -1;
      int layerNumber   = -1;
      int counterNumber = -1;
      CrvHelper::GetCrvCounterInfo(CRS, barIndex, sectorNumber, moduleNumber, layerNumber, counterNumber);

      //Reco pulses information
      CLHEP::Hep3Vector HitPos = CrvHelper::GetCrvCounterPos(CRS, barIndex);
      recoInfo.emplace_back(tdet->toDetector(HitPos), barIndex.asInt(), sectorNumber, crvRecoPulse->GetSiPMNumber(),
          crvRecoPulse->GetROC(), crvRecoPulse->GetFEB(), crvRecoPulse->GetFEBchannel(),
          crvRecoPulse->GetPEs(), crvRecoPulse->GetPEsPulseHeight(), crvRecoPulse->GetPulseHeight(),
          crvRecoPulse->GetPulseBeta(), crvRecoPulse->GetPulseFitChi2(), crvRecoPulse->GetPulseTime(), crvHitIndex, crvRecoPulse->GetSequenceIndex());

      //MCtruth pulses information
      if(!crvDigiMCs.isValid())
      {
        MCInfo.emplace_back();
        continue;
      }

      double visibleEnergyDeposited  = 0;
      double earliestHitTime         = 0;
      double avgHitTime         = 0;
      CLHEP::Hep3Vector earliestHitPos;
      CLHEP::Hep3Vector avgHitPos;
      art::Ptr<SimParticle> mostLikelySimParticle;
      //for this reco pulse
      CrvMCHelper::GetInfoFromCrvRecoPulse(crvRecoPulse, crvDigiMCs, visibleEnergyDeposited,earliestHitTime, earliestHitPos, avgHitTime, avgHitPos,
                                           mostLikelySimParticle, ewmh);

      bool hasMCInfo = (mostLikelySimParticle.isNonnull()?true:false); //MC
      if(hasMCInfo)
      {
        const art::Ptr<SimParticle> &primaryParticle = FindPrimaryParticle(mostLikelySimParticle);
        const art::Ptr<SimParticle> &parentParticle = FindParentParticle(mostLikelySimParticle);
        const art::Ptr<SimParticle> &gparentParticle = FindGParentParticle(mostLikelySimParticle);
        if(!primaryParticle.isNonnull() || !parentParticle.isNonnull() || !gparentParticle.isNonnull()) {
          MCInfo.emplace_back();
          continue;
        }
        MCInfo.emplace_back(true, mostLikelySimParticle->pdgId(),
            primaryParticle->pdgId(),
            primaryParticle->startMomentum().e() - primaryParticle->startMomentum().m(),
            tdet->toDetector(primaryParticle->startPosition()),
            parentParticle->pdgId(),
            parentParticle->startMomentum().e()  - parentParticle->startMomentum().m(),
            tdet->toDetector(parentParticle->startPosition()),
            gparentParticle->pdgId(),
            gparentParticle->startMomentum().e() - gparentParticle->startMomentum().m(),
            tdet->toDetector(gparentParticle->startPosition()),
            tdet->toDetector(avgHitPos),
            avgHitTime,
            visibleEnergyDeposited);
      }
      else
        MCInfo.emplace_back();
    }

  } //FillCrvPulseInfoCollections

  // Fill digis struct
  void CrvInfoHelper::FillCrvDigiInfoCollections (
      art::Handle<CrvDigiCollection> const& crvDigis,
      CrvWaveformInfoCollection &digiInfo){

    GeomHandle<CosmicRayShield> CRS;

    // Fill digis/waveforminfo struct
    for(size_t j=0; j<crvDigis->size(); j++)
    {
      mu2e::CrvDigi const& digi(crvDigis->at(j));
      for(size_t k=0; k<digi.GetADCs().size(); k++)
        digiInfo.emplace_back(digi.GetADCs()[k], (digi.GetStartTDC()+k)*CRVDigitizationPeriod, digi.GetScintillatorBarIndex().asInt(), digi.GetSiPMNumber(),
                              digi.GetROC(), digi.GetFEB(), digi.GetFEBchannel());
    }
  } // FillCrvDigiInfoCollections

}
