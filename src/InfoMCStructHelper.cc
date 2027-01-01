//
// Namespace for collecting tools used in MC truth evaluation
// Original author: Dave Brown (LBNL) 8/10/2016
//
#include "EventNtuple/inc/InfoMCStructHelper.hh"
#include "Offline/MCDataProducts/inc/StepPointMC.hh"
#include "Offline/MCDataProducts/inc/SimParticle.hh"
#include "Offline/MCDataProducts/inc/MCRelationship.hh"
#include "cetlib_except/exception.h"

#include "Offline/TrackerGeom/inc/Tracker.hh"
#include "Offline/Mu2eUtilities/inc/TwoLinePCA.hh"
#include "Offline/DataProducts/inc/EventWindowMarker.hh"
#include "Offline/DataProducts/inc/VirtualDetectorId.hh"

#include "Offline/GlobalConstantsService/inc/GlobalConstantsHandle.hh"
#include "Offline/GlobalConstantsService/inc/ParticleDataList.hh"
#include "Offline/GlobalConstantsService/inc/PhysicsParams.hh"
#include "Offline/GeometryService/inc/GeomHandle.hh"
#include "Offline/GeometryService/inc/DetectorSystem.hh"
#include "Offline/CalorimeterGeom/inc/Calorimeter.hh"
#include "Offline/CalorimeterGeom/inc/Crystal.hh"
#include "Offline/TrackerGeom/inc/Tracker.hh"
#include "art/Framework/Principal/Handle.h"
#include "art/Framework/Principal/Event.h"

#include <map>
#include <limits>

namespace mu2e {

  namespace {
    // id of the first simulation-stage piece of this particle, as in
    // SimParticle::originParticle(), but stopping at a parent piece that was not kept
    int originId(SimParticle const& sp) {
      SimParticle const* piece = &sp;
      while (piece->selfParent() && piece->parent().isAvailable()) {
        piece = piece->parent().get();
      }
      return piece->id().asInt();
    }
  }

  InfoMCStructHelper::InfoMCStructHelper(const Config& conf) :
    _spctag(conf.spctag()), _mingood(conf.mingood()),
    _maxdt(conf.maxvddt()),
    _ewMarkerTag(conf.ewMarkerTag()) {
      // build the VDId -> SId map by hand
      _vdmap[VirtualDetectorId(VirtualDetectorId::TT_FrontHollow)] = SurfaceId("TT_Front");
      _vdmap[VirtualDetectorId(VirtualDetectorId::TT_Mid)] = SurfaceId("TT_Mid");
      _vdmap[VirtualDetectorId(VirtualDetectorId::TT_MidInner)] = SurfaceId("TT_Mid");
      _vdmap[VirtualDetectorId(VirtualDetectorId::TT_Back)] = SurfaceId("TT_Back");
      _vdmap[VirtualDetectorId(VirtualDetectorId::TT_OutSurf)] = SurfaceId("TT_Outer");
      _vdmap[VirtualDetectorId(VirtualDetectorId::TT_InSurf)] = SurfaceId("TT_Inner");
    }

  void InfoMCStructHelper::updateEvent(const art::Event& event) {
    event.getByLabel(_spctag,_spcH);
    _mbtime = GlobalConstantsHandle<PhysicsParams>()->getNominalDRPeriod();
    art::Handle<EventWindowMarker> ewMarkerHandle;
    event.getByLabel(_ewMarkerTag, ewMarkerHandle);
    const EventWindowMarker& ewMarker(*ewMarkerHandle);
    _onSpill = (ewMarker.spillType() == EventWindowMarker::SpillType::onspill);
  }

  void InfoMCStructHelper::fillTrkInfoMC(const KalSeed& kseed, const KalSeedMC& kseedmc, art::Handle<SurfaceStepCollection> surfaceStepsHandle, std::vector<TrkInfoMC>& all_trkinfomcs) {
    // use the primary match of the track
    // primary associated SimParticle
    TrkInfoMC trkinfomc;
    GeomHandle<DetectorSystem> det;
    if(kseedmc.simParticles().size() > 0){
      auto const& simp = kseedmc.simParticles().front();
      trkinfomc.valid = true;
      trkinfomc.nhits = simp._nhits; // number of hits from the primary particle
      trkinfomc.nactive = simp._nactive; // number of active hits from the primary particle

      static GlobalConstantsHandle<ParticleDataList> pdt;
      auto charge = pdt->particle(simp._pdg).charge();

      XYZTVectorF mom = XYZTVectorF(simp._mom);
      CLHEP::Hep3Vector posInMu2e(simp._pos.x(), simp._pos.y(), simp._pos.z());
      XYZVectorF pos = XYZVectorF(det->toDetector(posInMu2e));
      ROOT::Math::XYZTVector pos0(pos.x(), pos.y(), pos.z(), simp._pos.t());
      ROOT::Math::PxPyPzMVector mom0(mom.x(), mom.y(), mom.z(),  pdt->particle(simp._pdg).mass());

      GeomHandle<BFieldManager> bfmgr;
      mu2e::GeomHandle<mu2e::Tracker> tracker;
      auto tracker_origin = det->toMu2e(tracker->origin());
      XYZVectorF pos3Vec = XYZVectorF(tracker_origin.x(),tracker_origin.y(),tracker_origin.z());
      ROOT::Math::XYZVector bnom(bfmgr->getBField(pos3Vec).x(),bfmgr->getBField(pos3Vec).y(),bfmgr->getBField(pos3Vec).z());
      //XYZVectorF pos_in_Mu2e = XYZVectorF(simp._pos);
      //ROOT::Math::XYZVector bnom(bfmgr->getBField(pos_in_Mu2e).x(),bfmgr->getBField(pos_in_Mu2e).y(),bfmgr->getBField(pos_in_Mu2e).z());
      KinKal::LoopHelix lh(pos0, mom0, charge, bnom);
      trkinfomc.maxr =sqrt(lh.cx()*lh.cx()+lh.cy()*lh.cy())+fabs(lh.rad());
      trkinfomc.rad = lh.rad();
      trkinfomc.lam = lh.lam();
      trkinfomc.cx = lh.cx();
      trkinfomc.cy = lh.cy();
      trkinfomc.phi0= lh.phi0();
      trkinfomc.t0 = lh.t0();
      // SurfaceStep counts
      const static SurfaceId ipasid(SurfaceIdDetail::IPA);
      const static SurfaceId stsid(SurfaceIdDetail::ST_Foils,-1);
      if(surfaceStepsHandle.isValid()){
        auto const& surfsteps = *surfaceStepsHandle;
        for (auto const& ss : surfsteps) {
          if(ss.simParticle()->id() == simp._spkey){
            if(ss.surfaceId() == ipasid){
              if(ss.momentum().Z() > 0)
                ++trkinfomc.nipadown;
              else
                ++trkinfomc.nipaup;
            }
            if(ss.surfaceId() == stsid){
              if(ss.momentum().Z() > 0)
                ++trkinfomc.nstdown;
              else
                ++trkinfomc.nstup;
            }
          }
        }
      }
    }

    fillTrkInfoMCDigis(kseed, kseedmc, trkinfomc);
    all_trkinfomcs.push_back(trkinfomc);
  }

  void InfoMCStructHelper::fillTrkInfoMCDigis(const KalSeed& kseed, const KalSeedMC& kseedmc, TrkInfoMC& trkinfomc) {
    trkinfomc.ndigi = 0; trkinfomc.ndigigood = 0, trkinfomc.nambig = 0;
    // record the overall direction of the fit, to test for reflection
    double t0;
    auto fdir = kseed.t0Segment(t0)->linearize(kseed.status()).direction();
    // find the maximum momentum (should be the earliest)
    double maxmom = -1.0;
    float mintime = std::numeric_limits<float>::max();
    float maxmomtime = mintime;
    size_t i_digi_mom, i_digi_time;
    for(size_t i_digi = 0; i_digi < kseedmc._tshmcs.size(); ++i_digi) {
      const auto& tshmc = kseedmc._tshmcs.at(i_digi);
      if (tshmc.containsSimulation() && tshmc._spindex == 0 && tshmc.particleMomentum().Dot(fdir) > 0.0){
        double tshmcmom = static_cast<double>(tshmc.particleMomentum().R());
        if(tshmcmom > maxmom){
          maxmom = tshmcmom;
          maxmomtime = tshmc.stepTime();
          i_digi_mom = i_digi;
        }
        if(tshmc.stepTime() < mintime){
          mintime = tshmc.stepTime();
          i_digi_time = i_digi;
        }
      }
    }
    // temporary test
    if(fabs(maxmomtime-mintime)>1e-15){
      std::cout << "Time and momentum ordering don't agree! Delta time = " << mintime - maxmomtime
      << " direction " << fdir << " idigi mom " << i_digi_mom << " idigi time " << i_digi_time << std::endl;

      for(size_t i_digi = 0; i_digi < kseedmc._tshmcs.size(); ++i_digi) {
        const auto& tshmc = kseedmc._tshmcs.at(i_digi);
        if(fabs(tshmc.particleMomentum().Dot(fdir)) < 1)
          std::cout << "digi " << i_digi << " time " << tshmc.stepTime() << " mom " << tshmc.particleMomentum().R() << " posz "
            << tshmc.clusterPosition().Z() << " posrho " << tshmc.clusterPosition().Rho() << " dirdot " << tshmc.particleMomentum().Dot(fdir) << std::endl;
      }
    }
    // now filter and count
    for(size_t i_digi = 0; i_digi < kseedmc._tshmcs.size(); ++i_digi) {
      const auto& tshmc = kseedmc._tshmcs.at(i_digi);
      // count digis from the track's main particle, which is SimPartStub 0. The stub's _rel is
      // its relationship to the event primary, not to the track, so it is not used here.
      if (tshmc.containsSimulation() && tshmc._spindex == 0) {
        ++trkinfomc.ndigi;
        if(tshmc.particleMomentum().Dot(fdir) > 0.0 && tshmc.particleMomentum().R()/maxmom > _mingood){ // filter out albedo and reflection branches and catastrophic brehms
          ++trkinfomc.ndigigood;
          // easiest way to get MC ambiguity is through info object
          TrkStrawHitInfoMC tshinfomc;
          fillHitInfoMC(kseedmc,tshinfomc,tshmc);
          // the MCDigi list can be longer than the # of TrkStrawHits in the seed:
          if(i_digi < kseed.hits().size()){
            const auto& ihit = kseed.hits().at(i_digi);
            if(ihit.flag().hasAllProperties(StrawHitFlag::active) && ihit.ambig()*tshinfomc.ambig > 0) {
              ++trkinfomc.nambig;
            }
          }
        }
      }
    }
  }

  void InfoMCStructHelper::fillHitInfoMC(const KalSeedMC& kseedmc, TrkStrawHitInfoMC& tshinfomc, const TrkStrawHitMC& tshmc) {
    auto const& simPart = kseedmc.simParticle(tshmc._spindex);
    tshinfomc.pdg = simPart._pdg;
    tshinfomc.startCode = simPart._proc;
    tshinfomc.gen = simPart._gid.id();
    tshinfomc.rel = simPart._rel;
    tshinfomc.earlyend = tshmc._earlyend._end;
    tshinfomc.t0 = tshmc._time;
    tshinfomc.tdrift = tshmc._tdrift;
    tshinfomc.rdrift = tshmc._rdrift;
    tshinfomc.tprop = tshmc._tprop;
    tshinfomc.edep = tshmc._energySum;
    tshinfomc.mom = tshmc._mom.R();
    tshinfomc.cpos  = tshmc._cpos;
    tshinfomc.len = tshmc._wireLen;
    tshinfomc.twdot = tshmc._wireDot;
    tshinfomc.doca = tshmc._wireDOCA;
    tshinfomc.dist = fabs(tshmc._wireDOCA);
    tshinfomc.strawdoca = tshmc._strawDOCA;
    tshinfomc.phi = tshmc._wirePhi;
    tshinfomc.strawphi = tshmc._strawPhi;
    tshinfomc.lang = fabs(fmod(tshmc._wirePhi,M_PI));
    if (tshinfomc.lang > M_PI_2) tshinfomc.lang = M_PI - tshinfomc.lang;
    tshinfomc.lang = M_PI_2 - tshinfomc.lang; // currently in tshinfo lang is calculated perpendicular to drift direction
    tshinfomc.tau = tshmc._wireTau;
    tshinfomc.cdist = sqrt(tshinfomc.doca*tshinfomc.doca+tshinfomc.tau*tshinfomc.tau);
    tshinfomc.ambig = tshmc._wireDOCA > 0 ? 1 : -1;
  }

  void InfoMCStructHelper::fillAllSimInfos(const KalSeedMC& kseedmc, const PrimaryParticle& primary, std::vector<std::vector<SimInfo>>& all_siminfos, int n_generations, int n_match) {
    std::vector<SimInfo> siminfos;

    // interpret -1 as no llimit
    if (n_generations == -1) {
      n_generations = std::numeric_limits<int>::max();
    }
    if (n_match == -1 ) {
      n_match = std::numeric_limits<int>::max();
    }

    //create vector of art Ptr to particles:
    std::vector<art::Ptr<SimParticle> > allParts;

    //loop over all sime particles in KalSeedMC
    for(int imatch = 0 ; imatch < std::min(n_match,static_cast<int>(kseedmc.simParticles().size())); ++imatch) {
      auto trkprimaryptr = kseedmc.simParticle(imatch).simParticle(_spcH);
      auto trkprimary = trkprimaryptr->originParticle();
      auto current_sim_particle_ptr = trkprimaryptr;
      auto current_sim_particle = trkprimary;

      for (int i_generation = 0; i_generation < n_generations; ++i_generation) {
        bool isSame = false;
        for(unsigned int ipart = 0; ipart < allParts.size() ; ipart++){
          MCRelationship checkrel(current_sim_particle_ptr,allParts.at(ipart));
          if(checkrel==MCRelationship::same) {
            isSame = true;
          }
        }
        if(!isSame) { allParts.push_back(current_sim_particle_ptr); }

        SimInfo sim_info;
        fillSimInfo(current_sim_particle, sim_info);
        // In staged MC a particle is split into one SimParticle per stage.
        // current_sim_particle is the first stage, so the start values above
        // describe where the particle was created. Take the end values from
        // current_sim_particle_ptr instead: the stage that made the track hits
        // (generation 0) or that produced the previous generation (e.g. the
        // muon at the point where it decayed), not the first stage, which may
        // end at a stage boundary such as a killer volume.
        fillSimInfoEnd(*current_sim_particle_ptr, sim_info);
        sim_info.trkrel = MCRelationship(current_sim_particle_ptr, trkprimaryptr);
        sim_info.rank = imatch;

        auto bestprimarysp = primary.primarySimParticles().front();
        MCRelationship bestrel;
        for(auto const& spp : primary.primarySimParticles()){
          MCRelationship mcrel(current_sim_particle_ptr, spp);
          if(mcrel > bestrel){
            bestrel = mcrel;
            bestprimarysp = spp;
          }
        }
        sim_info.prirel = bestrel;
        // only count hits for direct contributors
        if(i_generation == 0){
          sim_info.nhits = kseedmc.simParticle(imatch)._nhits;
          sim_info.nactive = kseedmc.simParticle(imatch)._nactive;
        }
        else { // don't set a rank for ancestor particles
          sim_info.rank = -1;
        }
        // record the index this object will have
        sim_info.index = siminfos.size();

        if(!isSame) {
          siminfos.push_back(sim_info);
        }

        if (current_sim_particle.parent().isNonnull()) {
          current_sim_particle_ptr = current_sim_particle.parent();
          current_sim_particle = current_sim_particle_ptr->originParticle();
        }
        else {
          break; // this particle doesn't have a parent
        }
      }

    }

    // Now add all the primary particles
    for(auto const& spp : primary.primarySimParticles()){
      // check whether we already put this primary in: allParts holds the particle of every entry in siminfos
      bool already_added = false;
      for (auto const& part : allParts) {
        if (MCRelationship(spp, part) == MCRelationship::same) {
          already_added = true;
          break;
        }
      }
      if (!already_added) {
        SimInfo sim_info;
        fillSimInfo(spp, sim_info);
        auto trkprimaryptr = kseedmc.simParticle().simParticle(_spcH);
        sim_info.trkrel = MCRelationship(spp, trkprimaryptr);
        sim_info.prirel = MCRelationship(spp, spp);
        sim_info.index = siminfos.size();
        siminfos.push_back(sim_info);
        allParts.push_back(spp);
      }
    }

    all_siminfos.push_back(siminfos);
  }


  void InfoMCStructHelper::fillSimInfo(const art::Ptr<SimParticle>& sp, SimInfo& siminfo) {
    if(sp.isNonnull()){
      fillSimInfo(*sp, siminfo);
    }
    else {
      siminfo.valid = false;
    }
  }

  void InfoMCStructHelper::fillSimInfo(const SimParticle& sp, SimInfo& siminfo) {
    GeomHandle<DetectorSystem> det;
    siminfo.valid = true;
    siminfo.id = sp.id().asInt();
    if(sp.genParticle().isNonnull()) { siminfo.gen = sp.genParticle()->generatorId().id(); }
    siminfo.startCode = sp.creationCode();
    siminfo.pdg = sp.pdgId();
    siminfo.time = sp.startGlobalTime();
    siminfo.mom = XYZVectorF(sp.startMomentum());
    siminfo.pos = XYZVectorF(det->toDetector(sp.startPosition()));
    fillSimInfoEnd(sp, siminfo);
  }

  void InfoMCStructHelper::fillSimInfoEnd(const SimParticle& sp, SimInfo& siminfo) {
    GeomHandle<DetectorSystem> det;
    siminfo.endid = sp.id().asInt();
    siminfo.stopCode = sp.stoppingCode();
    siminfo.endpos = XYZVectorF(det->toDetector(sp.endPosition()));
    siminfo.endmom = XYZVectorF(sp.endMomentum());
  }

  void InfoMCStructHelper::fillVDInfo(const KalSeed& kseed, const KalSeedMC& kseedmc, std::vector<std::vector<MCStepInfo>>& all_vdinfos) {
    std::vector<MCStepInfo> vdinfos;
    const auto& vdsteps = kseedmc._vdsteps;
    const auto& inters = kseed.intersections();
    double tmin = std::numeric_limits<float>::max();
    double tmax = std::numeric_limits<float>::lowest();
    size_t imin(0), imax(0);

    for (const auto& vdstep : vdsteps) {
      // record VD steps close in time and space with candidate samples (intersections)
      double corrected_time;
      if(_onSpill) {
        corrected_time = std::fmod(vdstep._time,_mbtime);
      } else {
        corrected_time = vdstep._time;
      }
      double dtmin = std::numeric_limits<float>::max();
      MCStepInfo vdinfo;
      for(size_t iinter=0; iinter < inters.size(); ++iinter){
        auto const& inter = inters[iinter];
        // make sure this is the same surface and that the particles are going in the same direction
        if(_vdmap[vdstep._vdid] == inter.surfaceId() && vdstep._mom.Dot(inter.intersection().pdir_) > 0.0){
          // there could still be multiple intersections if the particle reflected: check
          double dt = fabs(inter.time() - corrected_time);
          if(dt < _maxdt && dt < dtmin) {
            dtmin = dt;
            vdinfo.time = corrected_time; // use corrected time for early, late flagging.  Not sure if this affects anything
            vdinfo.mom = XYZVectorF(vdstep._mom);
            vdinfo.pos = XYZVectorF(vdstep._pos);
            vdinfo.vid = vdstep._vdid.id();
            vdinfo.iinter = iinter;
            vdinfo.sid = inter.surfaceId().id();
          }
        }
      }
      if(vdinfo.iinter >=0){
        vdinfos.push_back(vdinfo);
        if(vdinfo.time > tmax){
          tmax = vdinfo.time;
          imax = vdinfos.size()-1;
        }
        if(vdinfo.time < tmin){
          tmin = vdinfo.time;
          imin = vdinfos.size()-1;
        }
      }
    }
    if(vdinfos.size() > 0){
      vdinfos[imin].early = true;
      vdinfos[imax].late = true;
    }
    all_vdinfos.push_back(vdinfos);
  }

  void InfoMCStructHelper::fillHitInfoMCs(const KalSeed& kseed, const KalSeedMC& kseedmc, std::vector<std::vector<TrkStrawHitInfoMC>>& all_tshinfomcs) {
    unsigned nrecohit = kseed.hits().size();
    std::vector<TrkStrawHitInfoMC> tshinfomcs;
    for(size_t i_tshmc = 0; i_tshmc < kseedmc._tshmcs.size(); ++i_tshmc){
      auto const& tshmc = kseedmc._tshmcs[i_tshmc];
      TrkStrawHitInfoMC tshinfomc;
      fillHitInfoMC(kseedmc, tshinfomc, tshmc);
      tshinfomcs.push_back(tshinfomc);
      // mcdigis beyond the kalseed reco hit list are from the MC primary
      tshinfomcs.back().recohit = (i_tshmc < nrecohit);
    }
    all_tshinfomcs.push_back(tshinfomcs);
  }

  void InfoMCStructHelper::fillCaloClusterInfoMC(CaloClusterMC const& ccmc, std::vector<CaloClusterInfoMC>& ccimcs) {
    CaloClusterInfoMC ccimc;
    auto const& edeps = ccmc.energyDeposits();
    ccimc.nhits = ccmc.caloHitMCs().size();
    ccimc.nsim = edeps.size();
    ccimc.etot = ccmc.totalEnergyDep();
    ccimc.tavg = 0.;
    if (ccimc.nsim > 0){
      ccimc.eprimary = edeps.front().energyDep();
      ccimc.tprimary = edeps.front().time();
      ccimc.prel = edeps.front().rel();
      for (auto const& edep : edeps){
        ccimc.tavg += edep.time();
        auto simid = edep.sim()->id().asInt();
        ccimc.simParticleIds.push_back(simid);
        MCRelationship simRel(edep.sim(),edeps.front().sim());
        ccimc.simRelRels.push_back(simRel.relationship());
        ccimc.simRelRems.push_back(simRel.removal());
      }
      ccimc.tavg /= ccimc.nsim;
    }
    ccimcs.push_back(ccimc);
  }

  void InfoMCStructHelper::fillCaloHitInfoMC(CaloHitMC const& chmc, std::vector<CaloHitInfoMC>& chimcs, int clusterIdx, const CaloHitEntrant* entrant) {
    CaloHitInfoMC chimc;
    auto const& edeps = chmc.energyDeposits();
    if (entrant != nullptr && entrant->entrants().size() != edeps.size()) {
      throw cet::exception("EventNtuple") << "CaloHitEntrant has " << entrant->entrants().size()
          << " entrants but CaloHitMC has " << edeps.size() << " energy deposits\n";
    }
    chimc.crystalID_ = chmc.crystalID();
    chimc.nsim = edeps.size();
    chimc.eDep = chmc.totalEnergyDep();
    chimc.eDepG4 = chmc.totalEnergyDepG4();
    chimc.clusterIdx_ = clusterIdx;
    chimc.caloHitIdx_ = -1;
    if (chimc.nsim > 0){
      chimc.eprimary = edeps.front().energyDep();
      chimc.tprimary = edeps.front().time();
      size_t iedep = 0;
      for (auto const& edep : edeps){
        auto simid = edep.sim()->id().asInt();
        chimc.tDeps.push_back(edep.time());
        chimc.eDeps.push_back(edep.energyDep());
        chimc.momentumIns.push_back(edep.momentumIn());
        chimc.simParticleIds.push_back(simid);
        MCRelationship simRel(edep.sim(),edeps.front().sim());
        chimc.simRelRels.push_back(simRel.relationship());
        chimc.simRelRems.push_back(simRel.removal());

        // entrantSimIds aligned with simParticleIds; -1 marks a deposit the
        // upstream CaloEntrantTruthMaker could not resolve
        if (entrant != nullptr) {
          const auto& ep = entrant->entrants()[iedep];
          chimc.entrantSimIds.push_back(ep.isNonnull() ? ep->id().asInt() : -1);
        }
        ++iedep;
      }
    }
    chimcs.push_back(chimc);
  }

  void InfoMCStructHelper::fillCaloDigiMCInfo(CaloShowerSim const& shower, std::vector<CaloDigiMCInfo>& calodigimcs) {
    CaloDigiMCInfo calodigimc;
    auto const& steps = shower.caloShowerSteps();
    calodigimc.nsim = steps.size();
    calodigimc.energyCorr_ = shower.energyDep();
    calodigimc.timeCorr_ = shower.time();
    calodigimc.eDepG4 = shower.energyDepG4();
    calodigimc.eDep = shower.energyDep();
    calodigimc.eprimary = 0.0;
    calodigimc.tprimary = 0.0;
    calodigimc.crystalID_ = shower.crystalID();

    // Get crystal position from geometry

    mu2e::Calorimeter const &cal = *(mu2e::GeomHandle<mu2e::Calorimeter>());
    GeomHandle<DetectorSystem> det;
    Crystal const &crystal = cal.crystal(calodigimc.crystalID_);
    CLHEP::Hep3Vector position = crystal.position();
    CLHEP::Hep3Vector pos_detector = det->toDetector(position);
    calodigimc.posX_ = pos_detector.x();
    calodigimc.posY_ = pos_detector.y();
    calodigimc.diskID_ = crystal.diskID();

    if (calodigimc.nsim > 0 && steps.front()){
      calodigimc.eprimary = steps.front()->energyDepG4();
      calodigimc.tprimary = steps.front()->time();

      for (auto const& step : steps){
        if (step && step->simParticle()){
          auto simid = step->simParticle()->id().asInt();
          calodigimc.tDeps.push_back(step->time());
          calodigimc.eDeps.push_back(step->energyDepG4());
          calodigimc.momentumIns.push_back(step->momentumIn());
          calodigimc.simParticleIds.push_back(simid);
          MCRelationship simRel(step->simParticle(),steps.front()->simParticle());
          calodigimc.simRelRels.push_back(simRel.relationship());
          calodigimc.simRelRems.push_back(simRel.removal());

        }
      }
    }
    calodigimcs.push_back(calodigimc);
  }

  void InfoMCStructHelper::fillCaloDigiSimInfos(CaloShowerSim const& shower, std::vector<SimInfo>& cdsis) {
    auto const& steps = shower.caloShowerSteps();
    for (auto const& step : steps){
      if (step && step->simParticle()){
        auto simParticlePtr = step->simParticle();
        int simid = simParticlePtr->id().asInt();

        // Search that we didn't insert this particle already
        bool already_added = false;
        for (auto const& info : cdsis){
          if (info.id == simid){
            already_added = true;
            break;
          }
        }
        // It's new
        if (!already_added){
          SimInfo siminfo;
          fillSimInfo(simParticlePtr, siminfo);
          siminfo.index = cdsis.size();
          cdsis.push_back(siminfo);
        }
      }
    }
  }

  void InfoMCStructHelper::fillCaloSimInfos(CaloClusterMC const& ccmc, std::vector<SimInfo>& csis, PrimaryParticle const* primary) {
    auto const& edeps = ccmc.energyDeposits();
    for (auto const& edep : edeps){
      int simid = edep.sim()->id().asInt();

      //Search that we didn't insert this particle already
      bool already_added = false;
      for (auto const& info : csis){
        if (info.id == simid){
          already_added = true;
          break;
        }
      }
      //It's new
      if (!already_added){
        SimInfo siminfo;
        fillSimInfo(edep.sim(), siminfo);
        siminfo.index = csis.size();
        if(primary != nullptr) { // closest relationship to any of the primary particles
          MCRelationship bestrel;
          for(auto const& spp : primary->primarySimParticles()){
            MCRelationship mcrel(edep.sim(), spp);
            if(mcrel > bestrel) bestrel = mcrel;
          }
          siminfo.prirel = bestrel;
        }
        csis.push_back(siminfo);
      }
    }
  }

  void InfoMCStructHelper::fillExtraMCStepInfos(KalSeedMC const& kseedmc, StepPointMCCollection const& mcsteps,
                                                std::vector<MCStepInfos>& mcsics, std::vector<MCStepSummaryInfo>& mcssis) {
    MCStepInfos mcsic;
    MCStepSummaryInfo mcssi;
    GeomHandle<DetectorSystem> det;
    MCStepInfo mcsi;
    // only count the extra steps associated with the primary MC truth match
    auto simp = kseedmc.simParticle().simParticle(_spcH);
    //    std::cout << "KalSeedMC simp kep " << simp.key()
    //      << " start mom " << simp->startMomentum().vect()
    //      << " pos " << simp->startPosition() << std::endl;
    for(auto const& mcstep : mcsteps) {
      //     std::cout << "MCStep simp key " << mcstep.simParticle().key()
      //       << " start mom " << mcstep.simParticle()->startMomentum().vect()
      //       << " pos " << mcstep.simParticle()->startPosition() << std::endl;
      if(mcstep.simParticle().key() == simp.key()){
        // combine steps if they are in the same material.  They must be close in time too, since the particle may
        // re-enter the same material
        auto spos = XYZVectorF(det->toDetector(mcstep.position()));
        if(static_cast<int>(mcstep.volumeId()) == mcsi.vid && fabs(mcstep.time()-mcsi.time)<0.1 ){
          mcsi.de += mcstep.totalEDep();
          mcsi.dp += mcstep.postMomentum().mag() - mcstep.momentum().mag();
        } else {
          if(mcsi.valid()){
            // save this step
            mcsic.push_back(mcsi);
            // add its info to the summary
            mcssi.addStep(mcsi);
          }
          // initialize the new step
          mcsi.reset();
          mcsi.vid = mcstep.volumeId();
          mcsi.time = mcstep.time();
          mcsi.de = mcstep.totalEDep();
          mcsi.dp = mcstep.postMomentum().mag()- mcstep.momentum().mag();
          mcsi.mom = mcstep.momentum();
          mcsi.pos = spos;
          mcsi.simid = mcstep.simParticle()->id().asInt();
          mcsi.originid = originId(*mcstep.simParticle());
          mcsi.pdg = mcstep.simParticle()->pdgId();
          mcsi.startCode = mcstep.simParticle()->creationCode();
          mcsi.stopCode = mcstep.simParticle()->stoppingCode();
        }
      }
    }
    // finalize the last step
    if(mcsi.valid()){
      mcsic.push_back(mcsi);
      mcssi.addStep(mcsi);
    }
    mcsics.push_back(mcsic);
    mcssis.push_back(mcssi);
  }

  void InfoMCStructHelper::fillSurfaceStepInfos(KalSeedMC const& kseedmc, SurfaceStepCollection const& surfsteps,std::vector<SurfaceStepInfo>& ssic) {
    // only look at SurfaceSteps associated with the primary MC truth match particle
    auto simp = kseedmc.simParticle().simParticle(_spcH);
    for (auto const& ss : surfsteps) {
      if(ss.simParticle() == simp){
      //  std::cout << "Found matching surface step sid" << ss << " particle time " << simp->startGlobalTime() << std::endl;
        ssic.emplace_back(ss); // temporary
      }

    }
    //    std::sort(ssic.begin(),ssic.end(),[](const auto& a, const auto& b){return a.time < b.time;});
  }

  void InfoMCStructHelper::fillStepPointMCInfo(StepPointMCCollection const& mcsteps, MCStepInfos& mcstepinfos) {
    GeomHandle<DetectorSystem> det;
    MCStepInfo mcstepinfo;
    for(auto const& mcstep : mcsteps) {
      mcstepinfo.reset();
      mcstepinfo.vid = mcstep.volumeId();
      mcstepinfo.time = mcstep.time();
      mcstepinfo.de = mcstep.totalEDep();
      mcstepinfo.dp = mcstep.postMomentum().mag()- mcstep.momentum().mag();
      mcstepinfo.mom = mcstep.momentum();
      mcstepinfo.pos = XYZVectorF(det->toDetector(mcstep.position()));
      const auto& simParticle = mcstep.simParticle();
      mcstepinfo.simid = simParticle->id().asInt();
      mcstepinfo.originid = originId(*simParticle);
      mcstepinfo.pdg = simParticle->pdgId();
      mcstepinfo.startCode = simParticle->creationCode();
      mcstepinfo.stopCode = simParticle->stoppingCode();
      mcstepinfos.emplace_back(mcstepinfo);
    }
  }

  void InfoMCStructHelper::fillTrkCrvInfoMC(const TrkCrvMatchMC* mc, const art::ProductID& crvPid, std::vector<std::vector<TrkCrvCandInfoMC>>& cands,
                                            std::vector<std::vector<TrkCrvXingInfoMC>>& xings, std::vector<std::vector<TrkCrvTrueXingInfoMC>>& trues) {
    cands.emplace_back();
    xings.emplace_back();
    trues.emplace_back();
    if(mc == nullptr) return;
    for(auto const& c : mc->cands_) {
      TrkCrvCandInfoMC ci;
      ci.hasmc = c.hasMC_;
      ci.rel = c.rel_.relationship();
      ci.rem = c.rel_.removal();
      ci.edep_same = c.edepSame_;
      ci.edep_related = c.edepRelated_;
      ci.edep_total = c.edepTotal_;
      cands.back().push_back(ci);
    }
    for(size_t ir = 0; ir < mc->recoXingTruth_.size(); ++ir) {
      TrkCrvXingInfoMC xi;
      xi.truexing = mc->recoXingTruth_[ir];
      if(ir < mc->recoXingNeighbor_.size()) xi.nbrxing = mc->recoXingNeighbor_[ir];
      xings.back().push_back(xi);
    }
    // the matcher's cluster collection, from any candidate of the reco record
    art::ProductID clusterPid;
    if(mc->match_.isNonnull() && mc->match_.isAvailable() && !mc->match_->cands_.empty()) clusterPid = mc->match_->cands_.front().cluster_.id();
    for(auto const& x : mc->xings_) {
      TrkCrvTrueXingInfoMC ti;
      ti.sid = x.sid_.id().id();
      ti.sector = x.sector_;
      ti.rel = x.rel_.relationship();
      ti.rem = x.rel_.removal();
      if(x.sim_.isNonnull() && x.sim_.isAvailable()) ti.pdg = x.sim_->pdgId();
      ti.geom = x.geom_;
      ti.pos = XYZVectorF(x.pos_.X(), x.pos_.Y(), x.pos_.Z());
      ti.dir = XYZVectorF(x.dir_.X(), x.dir_.Y(), x.dir_.Z());
      ti.time = x.time_;
      ti.mom = x.mom_;
      ti.dedgeu = x.dEdgeU_;
      ti.dedgev = x.dEdgeV_;
      ti.hasdeposits = mc->hasDeposits_;
      ti.edep = x.edep_;
      ti.nlayers = x.nLayers_;
      ti.deppos = XYZVectorF(x.depPos_.X(), x.depPos_.Y(), x.depPos_.Z());
      ti.crvcoinc = (x.trueCluster_ >= 0 && crvPid.isValid() && clusterPid == crvPid) ? x.trueCluster_ : -1;
      ti.cand = x.trueCand_;
      ti.recoxing = x.recoXing_;
      trues.back().push_back(ti);
    }
  }
}
