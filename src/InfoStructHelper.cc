//
// Namespace for collecting tools used in TrkDiag tree filling
// Original author: A. Edmonds (November 2018)
//
#include "EventNtuple/inc/InfoStructHelper.hh"
#include "Offline/RecoDataProducts/inc/TrkStrawHitSeed.hh"
#include "KinKal/Trajectory/CentralHelix.hh"
#include "Offline/Mu2eKinKal/inc/WireHitState.hh"
#include "Offline/GeometryService/inc/GeomHandle.hh"
#include "Offline/GeometryService/inc/DetectorSystem.hh"
#include "Offline/TrackerGeom/inc/Tracker.hh"
#include "Offline/CalorimeterGeom/inc/Calorimeter.hh"
#include "Offline/CalorimeterGeom/inc/Crystal.hh"
#include "Offline/CaloCluster/inc/ClusterUtils.hh"
#include "Offline/DataProducts/inc/CaloConst.hh"
#include "Offline/DataProducts/inc/StrawId.hh"
#include <cmath>
#include <limits>
#include <string>

#include <algorithm>
#include <cstdint>

namespace mu2e {
  // TODO: Propose to delete this function since it is unused
  void InfoStructHelper::fillHitCount(StrawHitFlagCollection const& shfC, HitCount& hitcount) {
    hitcount.nsd = shfC.size();
    for(const auto& shf : shfC) {
      if(shf.hasAnyProperty(StrawHitFlag::energysel))++hitcount.nesel;
      if(shf.hasAnyProperty(StrawHitFlag::radsel))++hitcount.nrsel;
      if(shf.hasAnyProperty(StrawHitFlag::timesel))++hitcount.ntsel;
      if(shf.hasAnyProperty(StrawHitFlag::bkg))++hitcount.nbkg;
    }
  }

  void InfoStructHelper::fillHitCount(RecoCount const& nrec, HitCount& hitcount) {
    hitcount.nsd = nrec._nstrawdigi;
    // TODO: add other counts from RecoCount?
    hitcount.nesel = nrec._nshfesel;
    hitcount.nrsel = nrec._nshfrsel;
    hitcount.ntsel = nrec._nshftsel;
    hitcount.nbkg = nrec._nshfbkg;
  }

  void InfoStructHelper::fillTrkInfo(const KalSeed& kseed,std::vector<TrkInfo>& trkinfos) {
    TrkInfo trkinfo;

    if(kseed.status().hasAnyProperty(TrkFitFlag::kalmanConverged))
      trkinfo.status = 1;
    else if(kseed.status().hasAnyProperty(TrkFitFlag::kalmanOK))
      trkinfo.status = 2;
    else
      trkinfo.status = -1;
    trkinfo.fitflag = static_cast<unsigned>(std::stoul(kseed.status().hex(),nullptr,16)); // BitMap exposes its value only as hex

    if(kseed.status().hasAnyProperty(TrkFitFlag::FitOK)){
      trkinfo.goodfit = 1;
    } else
      trkinfo.goodfit = 0;

    if(kseed.status().hasAnyProperty(TrkFitFlag::MPRHelix))
      trkinfo.seedalg = 3;
    else if(kseed.status().hasAnyProperty(TrkFitFlag::APRHelix))
      trkinfo.seedalg = 2;
    else if(kseed.status().hasAnyProperty(TrkFitFlag::CPRHelix))
      trkinfo.seedalg = 1;
    else if(kseed.status().hasAnyProperty(TrkFitFlag::TPRHelix))
      trkinfo.seedalg = 0;

    if(kseed.status().hasAnyProperty(TrkFitFlag::KKLoopHelix)){
      trkinfo.fitalg =1;
    } else if(kseed.status().hasAnyProperty(TrkFitFlag::KKCentralHelix))
      trkinfo.fitalg = 2;
    else if(kseed.status().hasAnyProperty(TrkFitFlag::KKLine))
      trkinfo.fitalg = 3;
    else
      trkinfo.fitalg = 0;

    trkinfo.pdg = kseed.particle();

    fillTrkInfoHits(kseed, trkinfo);

    trkinfo.chisq = kseed.chisquared();
    trkinfo.ndof  = kseed.nDOF();
    trkinfo.fitcon = kseed.fitConsistency();
    trkinfo.nseg = kseed.nTrajSegments();
    trkinfo.maxgap = kseed._maxgap;
    trkinfo.avggap = kseed._avggap;
    auto const& smscale = kseed.strawMaterialScale();
    trkinfo.strawionscale = smscale.ionization_eloss_;
    trkinfo.strawionvarscale = smscale.ionization_elossvar_;
    trkinfo.strawscatvarscale = smscale.scatvar_;

    trkinfo.firsthit = kseed.hits().back()._ptoca;
    trkinfo.lasthit = kseed.hits().front()._ptoca;
    for(auto const& hit : kseed.hits()) {
      if(hit.flag().hasAnyProperty(StrawHitFlag::active)){
        if( trkinfo.firsthit > hit._ptoca)trkinfo.firsthit = hit._ptoca;
        if( trkinfo.lasthit < hit._ptoca)trkinfo.lasthit = hit._ptoca;
      }
    }

    // find intersections
    const static SurfaceId ipasid(SurfaceIdDetail::IPA);
    const static SurfaceId opasid(SurfaceIdDetail::OPA);
    const static SurfaceId tsdasid(SurfaceIdDetail::TSDA);
    const static SurfaceId stsid(SurfaceIdDetail::ST_Foils,-1);

    auto ipainters = kseed.intersections(ipasid);
    auto opainters = kseed.intersections(opasid);
    auto tsdainters = kseed.intersections(tsdasid);
    auto stinters = kseed.intersections(stsid);
    trkinfo.tsdainter = tsdainters.size() > 0;
    trkinfo.opainter = opainters.size() > 0;

    for(auto ipainter : ipainters) {
      if(ipainter->momentum3().Z() > 0.0)
        ++trkinfo.nipadown;
      else
        ++trkinfo.nipaup;
    }
    for(auto stinter : stinters) {
      if(stinter->momentum3().Z() > 0.0)
        ++trkinfo.nstdown;
      else
        ++trkinfo.nstup;
    }

    fillTrkInfoStraws(kseed, trkinfo);

    trkinfos.push_back(trkinfo);
  }

  void InfoStructHelper::fillTrkSegInfo(const KalSeed& kseed, std::vector<std::vector<TrkSegInfo>>& all_tsis) {
    std::vector<TrkSegInfo> tsis;
    for(auto const& kinter : kseed.intersections()) {
      TrkSegInfo tsi;
      tsi.mom = kinter.momentum3(); // momentum before traversing any material
      tsi.pos = kinter.position3();
      tsi.time = kinter.time();
      tsi.momerr = kinter.momerr();
      tsi.inbounds = kinter.inBounds();
      auto const& kkinter = kinter.intersection();
      if(kkinter.norm_.Mag2() > 0.0) tsi.ndot = kkinter.norm_.Unit().Dot(kinter.momentum3().Unit());
      if(kkinter.hascov_){
        tsi.inbfrac = kkinter.inbfrac_;
        // a non-positive diagonal (non-positive-definite projected covariance) is recorded as -1, the same as no covariance
        if(kkinter.pcov_(0,0) > 0.0) tsi.sigu = sqrt(kkinter.pcov_(0,0));
        if(kkinter.pcov_(1,1) > 0.0) tsi.sigv = sqrt(kkinter.pcov_(1,1));
      }
      tsi.gap = kinter.gap();
      tsi.sid = kinter.surfid_.id().id();
      tsi.sindex = kinter.surfid_.index();
      tsi.dmom = kinter.dMom();
      tsis.push_back(tsi);
    }
//    std::sort(tsis.begin(),tsis.end(),[](const auto& a, const auto& b){return a.time < b.time;});
    all_tsis.push_back(tsis);
  }

  void InfoStructHelper::fillLoopHelixInfo(const KalSeed& kseed, std::vector<std::vector<LoopHelixInfo>>& all_lhis) {
    std::vector<LoopHelixInfo> lhis;
    for(auto const& kinter : kseed.intersections()) {
      auto lh = kinter.loopHelix();
      LoopHelixInfo lhi;
      lhi.rad = lh.rad();
      lhi.lam = lh.lam();
      lhi.cx = lh.cx();
      lhi.cy = lh.cy();
      lhi.phi0 = lh.phi0();
      lhi.t0 = lh.t0();
      lhi.raderr = sqrt(lh.paramVar(KinKal::LoopHelix::rad_));
      lhi.lamerr = sqrt(lh.paramVar(KinKal::LoopHelix::lam_));
      lhi.cxerr = sqrt(lh.paramVar(KinKal::LoopHelix::cx_));
      lhi.cyerr = sqrt(lh.paramVar(KinKal::LoopHelix::cy_));
      lhi.phi0err = sqrt(lh.paramVar(KinKal::LoopHelix::phi0_));
      lhi.t0err = sqrt(lh.paramVar(KinKal::LoopHelix::t0_));
      // deprecated!
      lhi.maxr = lh.maxAxisDist();
      lhi.d0 = lh.minAxisDist();
      lhi.tanDip = 1.0/tan(lh.direction(lh.t0()).Theta());
      lhis.push_back(lhi);
    }
    all_lhis.push_back(lhis);
  }

  void InfoStructHelper::fillCentralHelixInfo(const KalSeed& kseed, std::vector<std::vector<CentralHelixInfo>>& all_chis) {
    std::vector<CentralHelixInfo> chis;
    for(auto const& kinter : kseed.intersections()) {
      auto ch = kinter.centralHelix();
      CentralHelixInfo chi;
      chi.d0 = ch.d0();
      chi.phi0 = ch.phi0();
      chi.omega = ch.omega();
      chi.z0 = ch.z0();
      chi.tanDip = ch.tanDip();
      chi.t0 = ch.t0();
      chi.d0err = sqrt(ch.paramVar(KinKal::CentralHelix::d0_));
      chi.phi0err = sqrt(ch.paramVar(KinKal::CentralHelix::phi0_));
      chi.omegaerr = sqrt(ch.paramVar(KinKal::CentralHelix::omega_));
      chi.z0err = sqrt(ch.paramVar(KinKal::CentralHelix::z0_));
      chi.tanDiperr = sqrt(ch.paramVar(KinKal::CentralHelix::tanDip_));
      chi.t0err = sqrt(ch.paramVar(KinKal::CentralHelix::t0_));
      // deprecated!
      chi.maxr = fabs(-1.0/ch.omega() - ch.d0());
      chis.push_back(chi);
    }
    all_chis.push_back(chis);
  }
  void InfoStructHelper::fillKinematicLineInfo(const KalSeed& kseed, std::vector<std::vector<KinematicLineInfo>>& all_klis) {
    std::vector<KinematicLineInfo> klis;
    for(auto const& kinter : kseed.intersections()) {
      auto kl = kinter.kinematicLine();
      KinematicLineInfo kli;
      kli.d0 = kl.d0();
      kli.phi0 = kl.phi0();
      kli.z0 = kl.z0();
      kli.theta = kl.theta();
      kli.mom = kl.mom();
      kli.t0 = kl.t0();
      kli.d0err = sqrt(kl.paramVar(KinKal::KinematicLine::d0_));
      kli.phi0err = sqrt(kl.paramVar(KinKal::KinematicLine::phi0_));
      kli.z0err = sqrt(kl.paramVar(KinKal::KinematicLine::z0_));
      kli.thetaerr = sqrt(kl.paramVar(KinKal::KinematicLine::theta_));
      kli.momerr = sqrt(kl.paramVar(KinKal::KinematicLine::mom_));
      kli.t0err = sqrt(kl.paramVar(KinKal::KinematicLine::t0_));
      klis.push_back(kli);
    }
    all_klis.push_back(klis);
 }

 void InfoStructHelper::fillMVAResultInfo(const MVAResult& mva, std::vector<MVAResultInfo>& all_mvas) {
    MVAResultInfo result;
    result.result = mva._value;
    result.valid = true;
    all_mvas.push_back(result);
 }

  void InfoStructHelper::fillTrkDtDtInfo(const KalSeedDtDt& dtdt,std::vector<TrkDtDtInfo>& trkinfo) {
    TrkDtDtInfo info;
    info.slope    = dtdt.slope_   ;
    info.offset   = dtdt.offset_  ;
    info.slopeUnc = dtdt.slopeUnc_;
    info.chisq    = dtdt.chisq_   ;
    info.dof      = dtdt.dof_     ;
    trkinfo.push_back(info);
  }

  void InfoStructHelper::fillTrkInfoHits(const KalSeed& kseed, TrkInfo& trkinfo) {
    static StrawHitFlag active(StrawHitFlag::active);
    std::set<unsigned> planes;
    std::set<unsigned> panels;
    // seed the minimum above any valid plane so the first active hit sets it
    uint16_t minplane(StrawId::_nplanes), maxplane(0);
    static StrawHitFlag allsel("EnergySelection:TimeSelection:RadiusSelection");
    static StrawHitFlag allrej("Background:Dead:Noisy");

    for (auto ihit = kseed.hits().begin(); ihit != kseed.hits().end(); ++ihit) {
      ++trkinfo.nhits;
      if (ihit->strawHitState() > WireHitState::inactive){
        ++trkinfo.nactive;
        planes.insert(ihit->strawId().plane());
        panels.insert(ihit->strawId().uniquePanel());
        minplane = std::min(minplane, ihit->strawId().plane());
        maxplane = std::max(maxplane, ihit->strawId().plane());
        if (ihit->strawHitState()==WireHitState::null) {
          ++trkinfo.nnullambig;
        }
        trkinfo.avgedep += ihit->_edep;
        // count active hits by flag state
        if(ihit->flag().hasAllProperties(StrawHitFlag::energysel))trkinfo.nesel++;
        if(ihit->flag().hasAllProperties(StrawHitFlag::radsel))trkinfo.nrsel++;
        if(ihit->flag().hasAllProperties(StrawHitFlag::timesel))trkinfo.ntsel++;
        if(ihit->flag().hasAllProperties(StrawHitFlag::bkg))trkinfo.nbkg++;
        if(ihit->flag().hasAllProperties(allsel) && (!ihit->flag().hasAnyProperty(allrej)))trkinfo.nsel++;
        // these variables are obsolete, use stereo hits instead TODO
        auto jhit = ihit; jhit++;
        if(jhit != kseed.hits().end() && ihit->strawId().uniquePanel() == jhit->strawId().uniquePanel()){
          ++trkinfo.ndouble;
          if(jhit->strawHitState()>WireHitState::inactive) { ++trkinfo.ndactive; }
        }
      }
      trkinfo.nplanes = planes.size();
      trkinfo.npanels = panels.size();
      // planespan stays 0 until there is an active hit
      trkinfo.planespan = (maxplane >= minplane) ? maxplane - minplane : 0;
    }
    trkinfo.avgedep /= trkinfo.nactive;
  }

  void InfoStructHelper::fillTrkInfoStraws(const KalSeed& kseed, TrkInfo& trkinfo) {
    trkinfo.nmat = 0; trkinfo.nmatactive = 0; trkinfo.radlen = 0.0;
    for (std::vector<TrkStraw>::const_iterator i_straw = kseed.straws().begin(); i_straw != kseed.straws().end(); ++i_straw) {
      ++trkinfo.nmat;
      if (i_straw->active()) {
        ++trkinfo.nmatactive;
        trkinfo.radlen += i_straw->_radlen;
      }
    }
  }

  void InfoStructHelper::fillHitInfo(const KalSeed& kseed, std::vector<std::vector<TrkStrawHitInfo>>& all_tshinfos, std::vector<std::vector<TrkStrawHitCalibInfo>>& all_tshcinfos, bool saveCalib ) {
    std::vector<TrkStrawHitInfo> tshinfos;
    std::vector<TrkStrawHitCalibInfo> tshcinfos;
    // loop over hits
    static StrawHitFlag active(StrawHitFlag::active);
    for(std::vector<TrkStrawHitSeed>::const_iterator ihit=kseed.hits().begin(); ihit != kseed.hits().end(); ++ihit) {
      TrkStrawHitInfo tshinfo;

      tshinfo.state = ihit->_ambig;
      tshinfo.usetot = ihit->_kkshflag.hasAnyProperty(KKSHFlag::tot);
      tshinfo.usedriftdt = ihit->_kkshflag.hasAnyProperty(KKSHFlag::driftdt);
      tshinfo.useabsdt = ihit->_kkshflag.hasAnyProperty(KKSHFlag::absdrift);
      tshinfo.usendvar = ihit->_kkshflag.hasAnyProperty(KKSHFlag::nhdrift);
      tshinfo.algo = ihit->_algo;
      tshinfo.frozen = ihit->_frozen;
      tshinfo.bkgqual = ihit->_bkgqual;
      tshinfo.signqual = ihit->_signqual;
      tshinfo.driftqual = ihit->_driftqual;
      tshinfo.chi2qual = ihit->_chi2qual;
      tshinfo.earlyend   = ihit->_eend.end();
      tshinfo.plane = ihit->strawId().plane();
      tshinfo.panel = ihit->strawId().panel();
      tshinfo.layer = ihit->strawId().layer();
      tshinfo.straw = ihit->strawId().straw();

      tshinfo.edep   = ihit->_edep;
      tshinfo.etime   = ihit->_etime;
      tshinfo.wdist   = ihit->_wdist;
      tshinfo.werr   = ihit->_werr;
      tshinfo.tottdrift = ihit->_tottdrift;
      tshinfo.tot = ihit->_tot;
      tshinfo.ptoca   = ihit->_ptoca;
      tshinfo.stoca   = ihit->_stoca;
      tshinfo.rdoca   = ihit->_rdoca;
      tshinfo.rdocavar   = ihit->_rdocavar;
      tshinfo.rdt   = ihit->_rdt;
      tshinfo.rtocavar   = ihit->_rtocavar;
      tshinfo.udoca   = ihit->_udoca;
      tshinfo.udocavar   = ihit->_udocavar;
      tshinfo.udt   = ihit->_udt;
      tshinfo.utocavar   = ihit->_utocavar;
      tshinfo.rupos   = ihit->_rupos;
      tshinfo.uupos   = ihit->_uupos;
      tshinfo.rdrift   = ihit->_rdrift;
      tshinfo.cdrift   = ihit->_cdrift;
      tshinfo.sderr   = ihit->_sderr;
      tshinfo.uderr   = ihit->_uderr;
      tshinfo.dvel   = ihit->_dvel;
      tshinfo.lang   = ihit->_lang;
      tshinfo.utresid   = ihit->_utresid;
      tshinfo.utresidmvar   = ihit->_utresidmvar;
      tshinfo.utresidpvar   = ihit->_utresidpvar;
      tshinfo.udresid   = ihit->_udresid;
      tshinfo.udresidmvar   = ihit->_udresidmvar;
      tshinfo.udresidpvar   = ihit->_udresidpvar;
      tshinfo.ulresid   = ihit->_ulresid;
      tshinfo.ulresidmvar   = ihit->_ulresidmvar;
      tshinfo.ulresidpvar   = ihit->_ulresidpvar;
      tshinfo.rtresid   = ihit->_rtresid;
      tshinfo.rtresidmvar   = ihit->_rtresidmvar;
      tshinfo.rtresidpvar   = ihit->_rtresidpvar;
      tshinfo.rdresid   = ihit->_rdresid;
      tshinfo.rdresidmvar   = ihit->_rdresidmvar;
      tshinfo.rdresidpvar   = ihit->_rdresidpvar;
      tshinfo.rlresid   = ihit->_rlresid;
      tshinfo.rlresidmvar   = ihit->_rlresidmvar;
      tshinfo.rlresidpvar   = ihit->_rlresidpvar;

      tshinfo.wdot = ihit->_wdot;
      tshinfo.poca = ihit->_upoca;
      tshinfo.ustrawdist = ihit->_ustrawdist;
      tshinfo.ustrawphi = ihit->_ustrawphi;
      tshinfo.uwirephi = ihit->_uwirephi;

      // count correlations with other TSH
      // OBSOLETE: replace this with a test for KinKal StrawHitClusters
      for(std::vector<TrkStrawHitSeed>::const_iterator jhit=kseed.hits().begin(); jhit != kseed.hits().end(); ++jhit) {
        if(jhit != ihit && ihit->strawId().plane() ==  jhit->strawId().plane() &&
            ihit->strawId().panel() == jhit->strawId().panel() ){
          tshinfo.dhit = true;
          if (jhit->flag().hasAllProperties(active)) {
            tshinfo.dactive = true;
            break;
          }
        }
      }
      tshinfos.push_back(tshinfo);

      if (saveCalib){
        TrkStrawHitCalibInfo tshcinfo;
        auto index = std::distance(kseed.hits().begin(), ihit);
        if (kseed.hitCalibInfos().size() == 0) {
          throw cet::exception("EventNtuple") << "Trying to fill the trkhitcalib branch of EventNtuple but there are no TrkStrawHitCalibs in the KalSeed. Either run on a reconstruction file with the correct data product or turn off this branch with physics.analyzers.EventNtuple.FillHitCalibInfo : false" << std::endl;
        }
        auto const& ical = kseed.hitCalibInfos()[index];
        tshcinfo.dDdX = ical._dDdX;
        tshcinfo.dDdPlane = ical._dDdPlaneAlign;
        tshcinfo.dDdPanel = ical._dDdPanelAlign;
        tshcinfo.dDdP = ical._dDdP;
        tshcinfo.dLdP = ical._dLdP;
        tshcinfos.push_back(tshcinfo);
      }
    }
    all_tshinfos.push_back(tshinfos);
    all_tshcinfos.push_back(tshcinfos);
  }

  void InfoStructHelper::fillMatInfo(const KalSeed& kseed, std::vector<std::vector<TrkStrawMatInfo>>& all_tminfos ) {
    std::vector<TrkStrawMatInfo> tminfos;
    // loop over sites, pick out the materials

    for(const auto& i_straw : kseed.straws()) {
      TrkStrawMatInfo tminfo;

      tminfo.plane = i_straw._straw.getPlane();
      tminfo.panel = i_straw._straw.getPanel();
      tminfo.layer = i_straw._straw.getLayer();
      tminfo.straw = i_straw._straw.getStraw();

      tminfo.active = i_straw.active();
      tminfo.hashit = i_straw.hasHit();
      tminfo.activehit = i_straw.activeHit();
      tminfo.drifthit = i_straw.driftHit();
      tminfo.dead = i_straw.dead();
      tminfo.dp = i_straw._dmom;
      tminfo.radlen = i_straw._radlen;
      tminfo.doca = i_straw._doca;
      tminfo.docavar = i_straw._docavar;
      tminfo.dirdot = i_straw._dirdot;
      tminfo.gaspath = i_straw._gaspath;
      tminfo.wallpath = i_straw._wallpath;
      tminfo.wirepath = i_straw._wirepath;
      tminfo.poca = i_straw._poca;
      tminfo.pcalc = i_straw._pcalc;
      tminfo.phi = i_straw._phi;
      // translate the position to local 'U' coordinates. nominal geometry is good enough for this
      GeomHandle<Tracker> nominalTracker_h;
      auto const& tracker = *nominalTracker_h;
      const Straw& straw = tracker.getStraw(i_straw._straw);
      tminfo.upos = (i_straw._poca - XYZVectorF(straw.getMidPoint())).Dot(XYZVectorF(straw.wireDirection()));
      tminfo.udist = fabs(tminfo.upos)-straw.halfLength();
      tminfos.push_back(tminfo);
    }
    all_tminfos.push_back(tminfos);
  }

  void InfoStructHelper::fillTrkCaloHitInfo(const KalSeed& kseed, std::vector<TrkCaloHitInfo>& all_tchinfos) {
    TrkCaloHitInfo tchinfo;
    if (kseed.hasCaloCluster()) {
      auto const& tch = kseed.caloHit();
      auto const& cc = tch.caloCluster();
      tchinfo.active = tch._flag.hasAllProperties(StrawHitFlag::active);
      tchinfo.did = cc->diskID();
      tchinfo.poca = tch._cpos;
      tchinfo.mom = tch._tmom;
      tchinfo.cdepth = tch._cdepth;
      tchinfo.trkdepth = tch._trkdepth;
      tchinfo.doca = tch._udoca;
      tchinfo.dt = tch._udt;
      tchinfo.ptoca = tch._uptoca;
      tchinfo.tocavar = tch._utocavar;
      tchinfo.tresid   = tch._tresid;
      tchinfo.tresidmvar   = tch._tresidmvar;
      tchinfo.tresidpvar   = tch._tresidpvar;
      tchinfo.ctime = cc->time();
      tchinfo.ctimeerr = cc->timeErr();
      tchinfo.csize = cc->size();
      tchinfo.edep = cc->energyDep();
      tchinfo.edeperr = cc->energyDepErr();
      // compute relative azimuth dot product
      auto rmomhat = XYZVectorF(tch._tmom.X(),tch._tmom.Y(),0.0).Unit();
      auto rhohat = XYZVectorF(tch._cpos.X(),tch._cpos.Y(),0.0).Unit();
      tchinfo.dphidot = rmomhat.Dot(rhohat);
    }
    all_tchinfos.push_back(tchinfo);
  }


  void InfoStructHelper::fillHelixInfo(HelixSeed const& hseed, std::vector<HelixInfo>& all_hinfos) {
    HelixInfo hinfo;
    // count hits, active and not
    hinfo.nch = hinfo.ncha = hinfo.nsh = hinfo.nsha = 0;
    for(auto const& hh : hseed.hits()) {
      hinfo.nch++;
      hinfo.nsh += hh.nStrawHits();
      if(!hh.flag().hasAnyProperty(StrawHitFlag::outlier)) {
        hinfo.ncha++;
        hinfo.nsha += hh.nStrawHits();
      }
    }
    if(hseed.status().hasAnyProperty(TrkFitFlag::MPRHelix))
      hinfo.flag = 3;
    else if(hseed.status().hasAnyProperty(TrkFitFlag::APRHelix))
      hinfo.flag = 2;
    else if(hseed.status().hasAnyProperty(TrkFitFlag::CPRHelix))
      hinfo.flag = 1;
    else if(hseed.status().hasAnyProperty(TrkFitFlag::TPRHelix))
      hinfo.flag = 0;

    hinfo.t0 = hseed.t0().t0();
    hinfo.t0err = hseed.t0().t0Err();
    hinfo.mom = 0.299792*hseed.helix().momentum()*_bz0; //FIXME!
    hinfo.radius = hseed.helix().radius();
    hinfo.lambda = hseed.helix().lambda();
    hinfo.rcent = hseed.helix().rcent();
    hinfo.fcent = hseed.helix().fcent();
    hinfo.fz0 = hseed.helix().fz0();
    hinfo.chi2xy = hseed.helix().chi2dXY();
    hinfo.chi2fz = hseed.helix().chi2dZPhi();
    // the calo cluster is reached through the time cluster, which may be absent
    if(hseed.timeCluster().isNonnull() && hseed.caloCluster().isNonnull())
      hinfo.ecalo = hseed.caloCluster()->energyDep();
    all_hinfos.emplace_back(hinfo);
  }

  void InfoStructHelper::fillHelixHitInfo(HelixSeed const& hseed, std::vector<std::vector<EventNtupleComboHitInfo>>& all_infos) {
    std::vector<EventNtupleComboHitInfo> infos;
    infos.reserve(hseed.hits().size());
    for(auto const& hit : hseed.hits()) fillComboHitInfo(hit, infos);
    all_infos.emplace_back(std::move(infos));
  }

  namespace {
    // The hit indices of a time cluster are only meaningful against the collection it was built from, and nothing in the
    // data product records which one that was. A wrong collection usually still has every index in range, so also
    // require the straw hit count to add up
    std::vector<ComboHit const*> timeClusterHits(TimeCluster const& tc, ComboHitCollection const& chcol) {
      std::vector<ComboHit const*> hits;
      hits.reserve(tc.nhits());
      unsigned nsh(0);
      for(auto index : tc.hits()) {
        if(index >= chcol.size())
          throw cet::exception("EventNtuple") << "Time cluster hit index " << index << " is outside the combo hit collection of size "
                                              << chcol.size() << ": check timeclusters.comboHitTags";
        hits.push_back(&chcol[index]);
        nsh += chcol[index].nStrawHits();
      }
      if(tc.nStrawHits() > 0 && nsh != tc.nStrawHits())
        throw cet::exception("EventNtuple") << "Time cluster has " << tc.nStrawHits() << " straw hits but its indices select " << nsh
                                            << " from the combo hit collection: check timeclusters.comboHitTags";
      return hits;
    }

    // straw-hit-weighted average energy deposition
    float averageEDep(std::vector<ComboHit const*> const& hits) {
      float sum(0.f);
      unsigned nsh(0);
      for(auto hit : hits) {
        sum += hit->energyDep()*hit->nStrawHits();
        nsh += hit->nStrawHits();
      }
      return (nsh > 0) ? sum/nsh : -1.f;
    }
  }

  void InfoStructHelper::fillComboHitInfo(ComboHit const& hit, std::vector<EventNtupleComboHitInfo>& infos) {
    EventNtupleComboHitInfo info;
    info.plane = hit.strawId().plane();
    info.panel = hit.strawId().panel();
    info.layer = hit.strawId().layer();
    info.straw = hit.strawId().straw();
    info.nStrawHits = hit.nStrawHits();
    info.nCombo = hit.nCombo();
    info.time = hit.correctedTime();
    info.edep = hit.energyDep();
    info.qual = hit.qual();
    info.wdist = hit.wireDist();
    info.wres = hit.wireRes();
    info.tres = hit.transRes();
    info.pos = hit.pos();
    info.udir = hit.uDir();
    infos.emplace_back(info);
  }

  void InfoStructHelper::fillTimeClusterHitInfo(TimeCluster const& tc, ComboHitCollection const& chcol, std::vector<std::vector<EventNtupleComboHitInfo>>& all_infos) {
    std::vector<EventNtupleComboHitInfo> infos;
    infos.reserve(tc.nhits());
    for(auto hit : timeClusterHits(tc, chcol)) fillComboHitInfo(*hit, infos);
    all_infos.emplace_back(std::move(infos));
  }

  void InfoStructHelper::fillLineSeedHitInfo(CosmicTrackSeed const& seed, std::vector<std::vector<EventNtupleComboHitInfo>>& all_infos) {
    std::vector<EventNtupleComboHitInfo> infos;
    infos.reserve(seed.hits().size());
    for(auto const& hit : seed.hits()) fillComboHitInfo(hit, infos);
    all_infos.emplace_back(std::move(infos));
  }

  void InfoStructHelper::fillTimeClusterInfo(TimeCluster const& tc, std::vector<EventNtupleTimeClusterInfo>& infos, ComboHitCollection const* chcol) {
    EventNtupleTimeClusterInfo info;
    info.nhits = tc.nhits();
    info.nStrawHits = tc.nStrawHits();
    info.t0 = tc.t0().t0();
    if(chcol) info.edep = averageEDep(timeClusterHits(tc, *chcol)); // only defined if the combo hit collection is available
    info.pos = tc.position();
    if(tc.hasCaloCluster()) { // only defined if a calo cluster is associated with the time cluster
      info.ecalo = tc.caloCluster()->energyDep();
      info.tcalo = tc.caloCluster()->time();
    }
    infos.emplace_back(info);
  }

  void InfoStructHelper::fillTimeClusterInfo(art::Ptr<TimeCluster> const& ptr, std::vector<EventNtupleTimeClusterInfo>& infos, ComboHitCollection const* chcol) {
    if(ptr.isNull()) return;
    fillTimeClusterInfo(*ptr, infos, chcol);
  }
  void InfoStructHelper::fillLineSeedInfo(CosmicTrackSeed const& seed, std::vector<LineSeedInfo>& infos) {
    LineSeedInfo info;
    const auto& track = seed.track();
    info.status = (seed.status().hasAnyProperty(TrkFitFlag::hitsOK)) ? 1 : -1;
    info.nhits = seed.hits().size();
    info.nStrawHits = seed.hits().nStrawHits();
    info.t0 = seed.t0().t0();
    std::vector<ComboHit const*> hits;
    hits.reserve(seed.hits().size());
    for(auto const& hit : seed.hits()) hits.push_back(&hit);
    info.edep = averageEDep(hits);
    info.d0 = track.d0();
    info.phi0 = track.phi0();
    info.z0 = track.z0();
    info.cos = track.cost();
    info.A0 = track.FitParams.A0;
    info.B0 = track.FitParams.B0;
    info.A1 = track.FitParams.A1;
    info.B1 = track.FitParams.B1;
    if(seed.hasCaloCluster()) { // only defined if a calo cluster is associated with the seed
      info.ecalo = seed.caloCluster()->energyDep();
      info.tcalo = seed.caloCluster()->time();
    }
    infos.emplace_back(info);

  }

  void InfoStructHelper::fillLumiStreamInfo(IntensityInfoCalo const& info, LumiStreamInfo& lumi) {
    lumi.nCaloHitsD0 = info.nCaloHitsD0();
    lumi.nCaloHitsD1 = info.nCaloHitsD1();
    lumi.caloEnergy  = info.caloEnergy ();
    for(size_t hit = 0; hit < info.nCaphriHits(); ++hit) {
      double energy; int ID;
      info.getCaphriHit(hit, energy, ID);
      lumi.caphriHitEnergies.emplace_back(energy);
      lumi.caphriHitIDs     .emplace_back(ID);
    }
    lumi.caphriIsValid = true;
  }

  void InfoStructHelper::fillLumiStreamInfo(IntensityInfoTimeCluster const& info, LumiStreamInfo& lumi, const bool is_protons) {
    if(is_protons) lumi.nProtonTCs   = info.nTCs();
    else           lumi.nElectronTCs = info.nTCs();
  }

  void InfoStructHelper::fillLumiStreamInfo(IntensityInfoTrackerHits const& info, LumiStreamInfo& lumi) {
    lumi.nTrackerHits = info.nTrackerHits();
  }

  void InfoStructHelper::fillCaloClusterInfo(const CaloCluster& ccptr, std::vector<CaloClusterInfo>& clusterinfos) {
    CaloClusterInfo clusterinfo;
    clusterinfo.diskID_ = ccptr.diskID();
    clusterinfo.time_ = ccptr.time();
    clusterinfo.timeErr_ = ccptr.timeErr();
    clusterinfo.energyDep_ = ccptr.energyDep();
    clusterinfo.energyDepErr_ = ccptr.energyDepErr();
    clusterinfo.cog_ = ccptr.cog3Vector();
    clusterinfo.size_ = ccptr.size();
    clusterinfo.isSplit_ = ccptr.isSplit();
    
    // Compute energy moments if cluster has hits
    if (!ccptr.caloHitsPtrVector().empty()) {
      auto cal = GeomHandle<Calorimeter>();
      ClusterUtils clusterUtils(*cal, ccptr);
      clusterinfo.secondMoment_ = clusterUtils.secondMoment();
      clusterinfo.e1_ = clusterUtils.e1();
      clusterinfo.e2_ = clusterUtils.e2();
      clusterinfo.e9_ = clusterUtils.e9();
      clusterinfo.e25_ = clusterUtils.e25();
    }
    
    clusterinfos.push_back(clusterinfo);
  }

  void InfoStructHelper::fillCaloHitInfo(const CaloHit& chptr, std::vector<CaloHitInfo>& hitinfos, int clusterIdx) {
    CaloHitInfo hitinfo;
    hitinfo.crystalId_ = chptr.crystalID();
    hitinfo.nSiPMs_ = chptr.nSiPMs();
    hitinfo.time_ = chptr.time();
    hitinfo.timeErr_ = chptr.timeErr();
    hitinfo.eDep_ = chptr.energyDep();
    hitinfo.eDepErr_ = chptr.energyDepErr();
    hitinfo.clusterIdx_ = clusterIdx;

    // Get crystal position from geometry
    if (hitinfo.crystalId_ < CaloConst::_nCrystal){
      auto cal = GeomHandle<Calorimeter>();
      auto& crystal = cal->crystal(hitinfo.crystalId_);
      hitinfo.crystalPos_ = cal->mu2eToTracker(crystal.position());
    }
    hitinfos.push_back(hitinfo);
  }

  void InfoStructHelper::fillCaloRecoDigiInfo(const CaloRecoDigi& crdptr, std::vector<CaloRecoDigiInfo>& recodigiinfos, int hitIdx) {
    CaloRecoDigiInfo recodigiinfo;
    recodigiinfo.eDep_ = crdptr.energyDep();
    recodigiinfo.eDepErr_ = crdptr.energyDepErr();
    recodigiinfo.time_ = crdptr.time();
    recodigiinfo.timeErr_ = crdptr.timeErr();
    recodigiinfo.chi2_ = crdptr.chi2();
    recodigiinfo.ndf_ = crdptr.ndf();
    recodigiinfo.pileUp_ = crdptr.pileUp();
    recodigiinfo.caloHitIdx_ = hitIdx;
    recodigiinfo.SiPMID_ = crdptr.SiPMID();
    recodigiinfos.push_back(recodigiinfo);
  }

  void InfoStructHelper::fillCaloDigiInfo(const CaloDigi& cdptr, std::vector<CaloDigiInfo>& digiinfos, int recodigiIdx) {
    CaloDigiInfo digiinfo;
    digiinfo.SiPMID_ = cdptr.SiPMID();
    digiinfo.t0_ = cdptr.t0();
    digiinfo.waveform_ = cdptr.waveform();
    digiinfo.peakpos_ = cdptr.peakpos();
    digiinfo.caloRecoDigiIdx_ = recodigiIdx;
    
    // Get crystal position from geometry
    if (digiinfo.SiPMID_ < CaloConst::_nCrystalChannel){
      int cryID = digiinfo.SiPMID_ / 2;
      auto cal = GeomHandle<Calorimeter>();
      auto& crystal = cal->crystal(cryID);
      digiinfo.crystalPos_ = cal->mu2eToTracker(crystal.position());
      digiinfo.diskID_ = crystal.diskID();
    }
    digiinfo.peakval_ = cdptr.waveform()[cdptr.peakpos()];
    digiinfos.push_back(digiinfo);
  }



  void InfoStructHelper::fillMSDHitInfo(const MSDHit& hit, std::vector<MSDHitInfo>& msdhitinfos) {
    MSDHitInfo msdhitinfo;
    msdhitinfo.channel = hit.channelID();
    msdhitinfo.time = hit.time();
    msdhitinfo.tot = hit.tot();
    msdhitinfos.push_back(msdhitinfo);
  }

  void InfoStructHelper::fillTrkCrvInfo(const TrkCrvMatch* match, const art::ProductID& crvPid, std::vector<TrkCrvInfo>& infos,
                                        std::vector<std::vector<TrkCrvXingInfo>>& xings, std::vector<std::vector<TrkCrvCandInfo>>& cands) {
    infos.emplace_back();
    xings.emplace_back();
    cands.emplace_back();
    if(match == nullptr) return;
    auto const& m = *match;
    auto& info = infos.back();
    info.matched = true;
    info.nxings = m.xings_.size();
    info.ncands = m.cands_.size();
    info.bestgeom = m.bestGeom_;
    info.besttime = m.bestTime_;
    info.refsid = m.refSurface_.id().id() == SurfaceIdDetail::unknown ? -1 : static_cast<int>(m.refSurface_.id().id());
    info.tref = m.tRef_;
    info.probe = m.probe_;
    info.timeoffset = m.timeOffset_;
    for(auto const& x : m.xings_) {
      TrkCrvXingInfo xi;
      xi.sid = x.sid_.id().id();
      xi.sector = x.sector_;
      xi.pos = XYZVectorF(x.pos_.X(), x.pos_.Y(), x.pos_.Z());
      xi.dir = XYZVectorF(x.dir_.X(), x.dir_.Y(), x.dir_.Z());
      xi.time = x.time_;
      xi.sigu = x.sigU();
      xi.sigv = x.sigV();
      xi.rhouv = (xi.sigu > 0 && xi.sigv > 0) ? x.cov_(0,1) / (xi.sigu * xi.sigv) : 0.f;
      xi.sigt = x.sigT_;
      xi.mom = x.mom_;
      xi.momerr = x.momErr_;
      xi.inbounds = x.inBounds_;
      xi.dedgeu = x.dEdgeU_;
      xi.dedgev = x.dEdgeV_;
      xi.edgesig = x.edgeSig_;
      xi.best = x.best_;
      xi.nlayers = std::min<size_t>(x.layers_.size(), CRVId::nLayers);
      for(int L = 0; L < xi.nlayers; ++L) {
        auto const& p = x.layers_[L];
        xi.probe_bar[L] = p.bar_;
        xi.probe_dbar[L] = p.dBar_ == INT8_MAX ? 127 : p.dBar_;
        xi.probe_upred[L] = p.uPred_;
        xi.probe_tpred[L] = p.tPred_;
        xi.probe_pe[L] = p.pe_;
        xi.probe_dt[L] = p.dt_;
        xi.probe_incluster[L] = p.inCluster_;
        xi.probe_utdiv[L] = p.uTdiv_;
      }
      xings.back().push_back(xi);
    }
    for(auto const& c : m.cands_) {
      TrkCrvCandInfo ci;
      ci.crvcoinc = (crvPid.isValid() && c.cluster_.id() == crvPid) ? static_cast<int>(c.cluster_.key()) : -1;
      ci.xing = c.xing_;
      ci.sector = c.sector_;
      ci.dtref = c.dtRef_;
      ci.dtreftof = c.dtRefToF_;
      ci.dtxing = c.dtXing_;
      ci.du = c.du_;
      ci.dv = c.dv_;
      ci.sigu = c.sigU();
      ci.sigv = c.sigV();
      ci.rhouv = (ci.sigu > 0 && ci.sigv > 0) ? c.cov_(0,1) / (ci.sigu * ci.sigv) : 0.f;
      ci.chi2 = c.chi2_;
      ci.ndof = c.ndof_;
      ci.nshare = c.nShare_;
      ci.flags = c.flags_;
      ci.geom = c.hasFlag(TrkCrvCandidate::geomCand);
      ci.time = c.hasFlag(TrkCrvCandidate::timeCand);
      ci.best = c.hasFlag(TrkCrvCandidate::bestForTrack);
      ci.bestforcluster = c.hasFlag(TrkCrvCandidate::bestForCluster);
      ci.exclusive = c.hasFlag(TrkCrvCandidate::exclusive);
      ci.bestinsector = c.hasFlag(TrkCrvCandidate::bestInSector);
      ci.samesector = c.hasFlag(TrkCrvCandidate::sameSector);
      ci.outofbounds = c.hasFlag(TrkCrvCandidate::outOfBounds);
      ci.singleended = c.hasFlag(TrkCrvCandidate::singleEnded);
      ci.multisector = c.hasFlag(TrkCrvCandidate::multiSector);
      ci.usedinfit = c.hasFlag(TrkCrvCandidate::usedInFit);
      if(ci.geom) ++info.ngeom;
      cands.back().push_back(ci);
    }
  }

  // stopping target material transit arcs (see TrkSTArcInfo.hh); a null transit gives an empty entry
  void InfoStructHelper::fillTrkSTArcInfo(const TrkMaterialTransit* transit, std::vector<std::vector<TrkSTArcInfo>>& all_arcs) {
    std::vector<TrkSTArcInfo> arcs;
    if(transit){
      for(auto const& arc : transit->arcs_){
        TrkSTArcInfo info;
        info.tentry = arc.tentry_;
        info.texit = arc.texit_;
        info.sentry = arc.sentry_.id();
        info.sexit = arc.sexit_.id();
        info.vollen = arc.vollen_;
        info.matlen = arc.matlen_;
        info.mom = arc.mom_;
        info.eloss = arc.eloss_;
        info.elossvar = arc.elossvar_;
        arcs.push_back(info);
      }
    }
    all_arcs.push_back(arcs);
  }
}
