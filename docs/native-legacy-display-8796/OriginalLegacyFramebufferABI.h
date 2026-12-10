// SPDX-License-Identifier: BSD-2-Clause-Patent
// 8796 NativeLegacyDisplay: same 0x1660 object/vtable shape as the original
// IOMobileFramebufferLegacy (168 IOService slots + 170 opaque guards).
#pragma once
#include <stdint.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <libkern/libkern.h>
extern "C" uintptr_t kona_legacy_guard(unsigned slot);
class NativeLegacyDisplay : public IOService {
 OSDeclareDefaultStructors(NativeLegacyDisplay)
 unsigned char originalPrivate[0x1660-sizeof(IOService)];
public:
 static constexpr uintptr_t kOriginalVtable = 0xfffffff006023260;
 static constexpr unsigned kVirtualEntries = 338;
 static constexpr unsigned kAbstractSlots[] = {211, 212, 242, 243, 292, 293, 321, 322, 329};
 void free() override;
 bool init(OSDictionary *properties) override;
 IOReturn setProperties(OSObject *properties) override;
 void systemWillShutdown(IOOptionBits options) override;
 IOService *probe(IOService *provider, SInt32 *score) override;
 bool start(IOService *provider) override;
 void stop(IOService *provider) override;
 IOWorkLoop *getWorkLoop() const override;
 IOReturn newUserClient(task_t task, void *security, UInt32 type, IOUserClient **client) override;
 IOReturn setPowerState(unsigned long ordinal, IOService *device) override;
 virtual uintptr_t opaque168() { return kona_legacy_guard(168); }
 virtual uintptr_t opaque169() { return kona_legacy_guard(169); }
 virtual uintptr_t opaque170() { return kona_legacy_guard(170); }
 virtual uintptr_t opaque171() { return kona_legacy_guard(171); }
 virtual uintptr_t opaque172() { return kona_legacy_guard(172); }
 virtual uintptr_t opaque173() { return kona_legacy_guard(173); }
 virtual uintptr_t opaque174() { return kona_legacy_guard(174); }
 virtual uintptr_t opaque175() { return kona_legacy_guard(175); }
 virtual uintptr_t opaque176() { return kona_legacy_guard(176); }
 virtual uintptr_t opaque177() { return kona_legacy_guard(177); }
 virtual uintptr_t opaque178() { return kona_legacy_guard(178); }
 virtual uintptr_t opaque179() { return kona_legacy_guard(179); }
 virtual uintptr_t opaque180() { return kona_legacy_guard(180); }
 virtual uintptr_t opaque181() { return kona_legacy_guard(181); }
 virtual uintptr_t opaque182() { return kona_legacy_guard(182); }
 virtual uintptr_t opaque183() { return kona_legacy_guard(183); }
 virtual uintptr_t opaque184() { return kona_legacy_guard(184); }
 virtual uintptr_t opaque185() { return kona_legacy_guard(185); }
 virtual uintptr_t opaque186() { return kona_legacy_guard(186); }
 virtual uintptr_t opaque187() { return kona_legacy_guard(187); }
 virtual uintptr_t opaque188() { return kona_legacy_guard(188); }
 virtual uintptr_t opaque189() { return kona_legacy_guard(189); }
 virtual uintptr_t opaque190() { return kona_legacy_guard(190); }
 virtual uintptr_t opaque191() { return kona_legacy_guard(191); }
 virtual uintptr_t opaque192() { return kona_legacy_guard(192); }
 virtual uintptr_t opaque193() { return kona_legacy_guard(193); }
 virtual uintptr_t opaque194() { return kona_legacy_guard(194); }
 virtual uintptr_t opaque195() { return kona_legacy_guard(195); }
 virtual uintptr_t opaque196() { return kona_legacy_guard(196); }
 virtual uintptr_t opaque197() { return kona_legacy_guard(197); }
 virtual uintptr_t opaque198() { return kona_legacy_guard(198); }
 virtual uintptr_t opaque199() { return kona_legacy_guard(199); }
 virtual uintptr_t opaque200() { return kona_legacy_guard(200); }
 virtual uintptr_t opaque201() { return kona_legacy_guard(201); }
 virtual uintptr_t opaque202() { return kona_legacy_guard(202); }
 virtual uintptr_t opaque203() { return kona_legacy_guard(203); }
 virtual uintptr_t opaque204() { return kona_legacy_guard(204); }
 virtual uintptr_t opaque205() { return kona_legacy_guard(205); }
 virtual uintptr_t opaque206() { return kona_legacy_guard(206); }
 virtual uintptr_t opaque207() { return kona_legacy_guard(207); }
 virtual uintptr_t opaque208() { return kona_legacy_guard(208); }
 virtual uintptr_t opaque209() { return kona_legacy_guard(209); }
 virtual uintptr_t opaque210() { return kona_legacy_guard(210); }
 virtual uintptr_t opaque211() { return kona_legacy_guard(211); }
 virtual uintptr_t opaque212() { return kona_legacy_guard(212); }
 virtual uintptr_t opaque213() { return kona_legacy_guard(213); }
 virtual uintptr_t opaque214() { return kona_legacy_guard(214); }
 virtual uintptr_t opaque215() { return kona_legacy_guard(215); }
 virtual uintptr_t opaque216() { return kona_legacy_guard(216); }
 virtual uintptr_t opaque217() { return kona_legacy_guard(217); }
 virtual uintptr_t opaque218() { return kona_legacy_guard(218); }
 virtual uintptr_t opaque219() { return kona_legacy_guard(219); }
 virtual uintptr_t opaque220() { return kona_legacy_guard(220); }
 virtual uintptr_t opaque221() { return kona_legacy_guard(221); }
 virtual uintptr_t opaque222() { return kona_legacy_guard(222); }
 virtual uintptr_t opaque223() { return kona_legacy_guard(223); }
 virtual uintptr_t opaque224() { return kona_legacy_guard(224); }
 virtual uintptr_t opaque225() { return kona_legacy_guard(225); }
 virtual uintptr_t opaque226() { return kona_legacy_guard(226); }
 virtual uintptr_t opaque227() { return kona_legacy_guard(227); }
 virtual uintptr_t opaque228() { return kona_legacy_guard(228); }
 virtual uintptr_t opaque229() { return kona_legacy_guard(229); }
 virtual uintptr_t opaque230() { return kona_legacy_guard(230); }
 virtual uintptr_t opaque231() { return kona_legacy_guard(231); }
 virtual uintptr_t opaque232() { return kona_legacy_guard(232); }
 virtual uintptr_t opaque233() { return kona_legacy_guard(233); }
 virtual uintptr_t opaque234() { return kona_legacy_guard(234); }
 virtual uintptr_t opaque235() { return kona_legacy_guard(235); }
 virtual uintptr_t opaque236() { return kona_legacy_guard(236); }
 virtual uintptr_t opaque237() { return kona_legacy_guard(237); }
 virtual uintptr_t opaque238() { return kona_legacy_guard(238); }
 virtual uintptr_t opaque239() { return kona_legacy_guard(239); }
 virtual uintptr_t opaque240() { return kona_legacy_guard(240); }
 virtual uintptr_t opaque241() { return kona_legacy_guard(241); }
 virtual uintptr_t opaque242() { return kona_legacy_guard(242); }
 virtual uintptr_t opaque243() { return kona_legacy_guard(243); }
 virtual uintptr_t opaque244() { return kona_legacy_guard(244); }
 virtual uintptr_t opaque245() { return kona_legacy_guard(245); }
 virtual uintptr_t opaque246() { return kona_legacy_guard(246); }
 virtual uintptr_t opaque247() { return kona_legacy_guard(247); }
 virtual uintptr_t opaque248() { return kona_legacy_guard(248); }
 virtual uintptr_t opaque249() { return kona_legacy_guard(249); }
 virtual uintptr_t opaque250() { return kona_legacy_guard(250); }
 virtual uintptr_t opaque251() { return kona_legacy_guard(251); }
 virtual uintptr_t opaque252() { return kona_legacy_guard(252); }
 virtual uintptr_t opaque253() { return kona_legacy_guard(253); }
 virtual uintptr_t opaque254() { return kona_legacy_guard(254); }
 virtual uintptr_t opaque255() { return kona_legacy_guard(255); }
 virtual uintptr_t opaque256() { return kona_legacy_guard(256); }
 virtual uintptr_t opaque257() { return kona_legacy_guard(257); }
 virtual uintptr_t opaque258() { return kona_legacy_guard(258); }
 virtual uintptr_t opaque259() { return kona_legacy_guard(259); }
 virtual uintptr_t opaque260() { return kona_legacy_guard(260); }
 virtual uintptr_t opaque261() { return kona_legacy_guard(261); }
 virtual uintptr_t opaque262() { return kona_legacy_guard(262); }
 virtual uintptr_t opaque263() { return kona_legacy_guard(263); }
 virtual uintptr_t opaque264() { return kona_legacy_guard(264); }
 virtual uintptr_t opaque265() { return kona_legacy_guard(265); }
 virtual uintptr_t opaque266() { return kona_legacy_guard(266); }
 virtual uintptr_t opaque267() { return kona_legacy_guard(267); }
 virtual uintptr_t opaque268() { return kona_legacy_guard(268); }
 virtual uintptr_t opaque269() { return kona_legacy_guard(269); }
 virtual uintptr_t opaque270() { return kona_legacy_guard(270); }
 virtual uintptr_t opaque271() { return kona_legacy_guard(271); }
 virtual uintptr_t opaque272() { return kona_legacy_guard(272); }
 virtual uintptr_t opaque273() { return kona_legacy_guard(273); }
 virtual uintptr_t opaque274() { return kona_legacy_guard(274); }
 virtual uintptr_t opaque275() { return kona_legacy_guard(275); }
 virtual uintptr_t opaque276() { return kona_legacy_guard(276); }
 virtual uintptr_t opaque277() { return kona_legacy_guard(277); }
 virtual uintptr_t opaque278() { return kona_legacy_guard(278); }
 virtual uintptr_t opaque279() { return kona_legacy_guard(279); }
 virtual uintptr_t opaque280() { return kona_legacy_guard(280); }
 virtual uintptr_t opaque281() { return kona_legacy_guard(281); }
 virtual uintptr_t opaque282() { return kona_legacy_guard(282); }
 virtual uintptr_t opaque283() { return kona_legacy_guard(283); }
 virtual uintptr_t opaque284() { return kona_legacy_guard(284); }
 virtual uintptr_t opaque285() { return kona_legacy_guard(285); }
 virtual uintptr_t opaque286() { return kona_legacy_guard(286); }
 virtual uintptr_t opaque287() { return kona_legacy_guard(287); }
 virtual uintptr_t opaque288() { return kona_legacy_guard(288); }
 virtual uintptr_t opaque289() { return kona_legacy_guard(289); }
 virtual uintptr_t opaque290() { return kona_legacy_guard(290); }
 virtual uintptr_t opaque291() { return kona_legacy_guard(291); }
 virtual uintptr_t opaque292() { return kona_legacy_guard(292); }
 virtual uintptr_t opaque293() { return kona_legacy_guard(293); }
 virtual uintptr_t opaque294() { return kona_legacy_guard(294); }
 virtual uintptr_t opaque295() { return kona_legacy_guard(295); }
 virtual uintptr_t opaque296() { return kona_legacy_guard(296); }
 virtual uintptr_t opaque297() { return kona_legacy_guard(297); }
 virtual uintptr_t opaque298() { return kona_legacy_guard(298); }
 virtual uintptr_t opaque299() { return kona_legacy_guard(299); }
 virtual uintptr_t opaque300() { return kona_legacy_guard(300); }
 virtual uintptr_t opaque301() { return kona_legacy_guard(301); }
 virtual uintptr_t opaque302() { return kona_legacy_guard(302); }
 virtual uintptr_t opaque303() { return kona_legacy_guard(303); }
 virtual uintptr_t opaque304() { return kona_legacy_guard(304); }
 virtual uintptr_t opaque305() { return kona_legacy_guard(305); }
 virtual uintptr_t opaque306() { return kona_legacy_guard(306); }
 virtual uintptr_t opaque307() { return kona_legacy_guard(307); }
 virtual uintptr_t opaque308() { return kona_legacy_guard(308); }
 virtual uintptr_t opaque309() { return kona_legacy_guard(309); }
 virtual uintptr_t opaque310() { return kona_legacy_guard(310); }
 virtual uintptr_t opaque311() { return kona_legacy_guard(311); }
 virtual uintptr_t opaque312() { return kona_legacy_guard(312); }
 virtual uintptr_t opaque313() { return kona_legacy_guard(313); }
 virtual uintptr_t opaque314() { return kona_legacy_guard(314); }
 virtual uintptr_t opaque315() { return kona_legacy_guard(315); }
 virtual uintptr_t opaque316() { return kona_legacy_guard(316); }
 virtual uintptr_t opaque317() { return kona_legacy_guard(317); }
 virtual uintptr_t opaque318() { return kona_legacy_guard(318); }
 virtual uintptr_t opaque319() { return kona_legacy_guard(319); }
 virtual uintptr_t opaque320() { return kona_legacy_guard(320); }
 virtual uintptr_t opaque321() { return kona_legacy_guard(321); }
 virtual uintptr_t opaque322() { return kona_legacy_guard(322); }
 virtual uintptr_t opaque323() { return kona_legacy_guard(323); }
 virtual uintptr_t opaque324() { return kona_legacy_guard(324); }
 virtual uintptr_t opaque325() { return kona_legacy_guard(325); }
 virtual uintptr_t opaque326() { return kona_legacy_guard(326); }
 virtual uintptr_t opaque327() { return kona_legacy_guard(327); }
 virtual uintptr_t opaque328() { return kona_legacy_guard(328); }
 virtual uintptr_t opaque329() { return kona_legacy_guard(329); }
 virtual uintptr_t opaque330() { return kona_legacy_guard(330); }
 virtual uintptr_t opaque331() { return kona_legacy_guard(331); }
 virtual uintptr_t opaque332() { return kona_legacy_guard(332); }
 virtual uintptr_t opaque333() { return kona_legacy_guard(333); }
 virtual uintptr_t opaque334() { return kona_legacy_guard(334); }
 virtual uintptr_t opaque335() { return kona_legacy_guard(335); }
 virtual uintptr_t opaque336() { return kona_legacy_guard(336); }
 virtual uintptr_t opaque337() { return kona_legacy_guard(337); }
};
static_assert(sizeof(NativeLegacyDisplay) == 0x1660, "8796 legacy framebuffer object size");
static_assert(338 == 168 + 170, "8796 vtable slot count");
static_assert(sizeof(NativeLegacyDisplay::kAbstractSlots)/sizeof(unsigned) == 9, "8796 pure slot count");
