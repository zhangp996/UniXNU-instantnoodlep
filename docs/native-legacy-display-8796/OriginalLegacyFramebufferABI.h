// SPDX-License-Identifier: BSD-2-Clause-Patent
// boot-ufs52m: kernel-owned class-name chain
// IOMobileFramebuffer : IOService -> IOMobileFramebufferService
// -> IOMobileFramebufferLegacy (0x1660, 338 slots).
#pragma once
#include <stdint.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <libkern/libkern.h>
extern "C" uintptr_t kona_legacy_guard(unsigned slot, uintptr_t callee);
extern "C" uintptr_t kona_legacy_abstract(unsigned slot);
class IOMobileFramebuffer : public IOService {
 OSDeclareDefaultStructors(IOMobileFramebuffer)
};
class IOMobileFramebufferService : public IOMobileFramebuffer {
 OSDeclareDefaultStructors(IOMobileFramebufferService)
};
class IOMobileFramebufferLegacy : public IOMobileFramebufferService {
 OSDeclareDefaultStructors(IOMobileFramebufferLegacy)
 unsigned char originalPrivate[0x1660-sizeof(IOMobileFramebufferService)];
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
 virtual uintptr_t opaque168() { return kona_legacy_guard(168, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque169() { return kona_legacy_guard(169, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque170() { return kona_legacy_guard(170, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque171() { return kona_legacy_guard(171, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque172() { return kona_legacy_guard(172, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque173() { return kona_legacy_guard(173, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque174() { return kona_legacy_guard(174, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque175() { return kona_legacy_guard(175, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque176() { return kona_legacy_guard(176, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque177() { return kona_legacy_guard(177, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque178() { return kona_legacy_guard(178, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque179() { return kona_legacy_guard(179, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque180() { return kona_legacy_guard(180, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque181() { return kona_legacy_guard(181, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque182() { return kona_legacy_guard(182, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque183() { return kona_legacy_guard(183, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque184() { return kona_legacy_guard(184, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque185() { return kona_legacy_guard(185, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque186() { return kona_legacy_guard(186, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque187() { return kona_legacy_guard(187, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque188() { return kona_legacy_guard(188, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque189() { return kona_legacy_guard(189, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque190() { return kona_legacy_guard(190, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque191() { return kona_legacy_guard(191, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque192() { return kona_legacy_guard(192, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque193() { return kona_legacy_guard(193, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque194() { return kona_legacy_guard(194, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque195() { return kona_legacy_guard(195, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque196() { return kona_legacy_guard(196, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque197() { return kona_legacy_guard(197, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque198() { return kona_legacy_guard(198, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque199() { return kona_legacy_guard(199, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque200() { return kona_legacy_guard(200, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque201() { return kona_legacy_guard(201, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque202() { return kona_legacy_guard(202, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque203() { return kona_legacy_guard(203, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque204() { return kona_legacy_guard(204, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque205() { return kona_legacy_guard(205, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque206() { return kona_legacy_guard(206, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque207() { return kona_legacy_guard(207, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque208() { return kona_legacy_guard(208, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque209() { return kona_legacy_guard(209, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque210() { return kona_legacy_guard(210, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque211() { return kona_legacy_abstract(211); }
 virtual uintptr_t opaque212() { return kona_legacy_abstract(212); }
 virtual uintptr_t opaque213() { return kona_legacy_guard(213, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque214() { return kona_legacy_guard(214, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque215() { return kona_legacy_guard(215, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque216() { return kona_legacy_guard(216, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque217() { return kona_legacy_guard(217, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque218() { return kona_legacy_guard(218, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque219() { return kona_legacy_guard(219, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque220() { return kona_legacy_guard(220, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque221() { return kona_legacy_guard(221, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque222() { return kona_legacy_guard(222, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque223() { return kona_legacy_guard(223, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque224() { return kona_legacy_guard(224, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque225() { return kona_legacy_guard(225, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque226() { return kona_legacy_guard(226, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque227() { return kona_legacy_guard(227, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque228() { return kona_legacy_guard(228, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque229() { return kona_legacy_guard(229, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque230() { return kona_legacy_guard(230, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque231() { return kona_legacy_guard(231, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque232() { return kona_legacy_guard(232, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque233() { return kona_legacy_guard(233, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque234() { return kona_legacy_guard(234, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque235() { return kona_legacy_guard(235, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque236() { return kona_legacy_guard(236, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque237() { return kona_legacy_guard(237, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque238() { return kona_legacy_guard(238, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque239() { return kona_legacy_guard(239, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque240() { return kona_legacy_guard(240, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque241() { return kona_legacy_guard(241, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque242() { return kona_legacy_abstract(242); }
 virtual uintptr_t opaque243() { return kona_legacy_abstract(243); }
 virtual uintptr_t opaque244() { return kona_legacy_guard(244, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque245() { return kona_legacy_guard(245, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque246() { return kona_legacy_guard(246, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque247() { return kona_legacy_guard(247, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque248() { return kona_legacy_guard(248, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque249() { return kona_legacy_guard(249, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque250() { return kona_legacy_guard(250, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque251() { return kona_legacy_guard(251, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque252() { return kona_legacy_guard(252, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque253() { return kona_legacy_guard(253, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque254() { return kona_legacy_guard(254, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque255() { return kona_legacy_guard(255, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque256() { return kona_legacy_guard(256, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque257() { return kona_legacy_guard(257, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque258() { return kona_legacy_guard(258, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque259() { return kona_legacy_guard(259, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque260() { return kona_legacy_guard(260, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque261() { return kona_legacy_guard(261, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque262() { return kona_legacy_guard(262, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque263() { return kona_legacy_guard(263, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque264() { return kona_legacy_guard(264, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque265() { return kona_legacy_guard(265, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque266() { return kona_legacy_guard(266, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque267() { return kona_legacy_guard(267, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque268() { return kona_legacy_guard(268, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque269() { return kona_legacy_guard(269, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque270() { return kona_legacy_guard(270, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque271() { return kona_legacy_guard(271, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque272() { return kona_legacy_guard(272, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque273() { return kona_legacy_guard(273, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque274() { return kona_legacy_guard(274, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque275() { return kona_legacy_guard(275, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque276() { return kona_legacy_guard(276, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque277() { return kona_legacy_guard(277, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque278() { return kona_legacy_guard(278, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque279() { return kona_legacy_guard(279, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque280() { return kona_legacy_guard(280, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque281() { return kona_legacy_guard(281, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque282() { return kona_legacy_guard(282, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque283() { return kona_legacy_guard(283, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque284() { return kona_legacy_guard(284, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque285() { return kona_legacy_guard(285, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque286() { return kona_legacy_guard(286, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque287() { return kona_legacy_guard(287, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque288() { return kona_legacy_guard(288, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque289() { return kona_legacy_guard(289, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque290() { return kona_legacy_guard(290, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque291() { return kona_legacy_guard(291, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque292() { return kona_legacy_abstract(292); }
 virtual uintptr_t opaque293() { return kona_legacy_abstract(293); }
 virtual uintptr_t opaque294() { return kona_legacy_guard(294, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque295() { return kona_legacy_guard(295, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque296() { return kona_legacy_guard(296, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque297() { return kona_legacy_guard(297, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque298() { return kona_legacy_guard(298, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque299() { return kona_legacy_guard(299, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque300() { return kona_legacy_guard(300, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque301() { return kona_legacy_guard(301, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque302() { return kona_legacy_guard(302, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque303() { return kona_legacy_guard(303, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque304() { return kona_legacy_guard(304, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque305() { return kona_legacy_guard(305, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque306() { return kona_legacy_guard(306, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque307() { return kona_legacy_guard(307, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque308() { return kona_legacy_guard(308, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque309() { return kona_legacy_guard(309, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque310() { return kona_legacy_guard(310, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque311() { return kona_legacy_guard(311, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque312() { return kona_legacy_guard(312, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque313() { return kona_legacy_guard(313, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque314() { return kona_legacy_guard(314, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque315() { return kona_legacy_guard(315, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque316() { return kona_legacy_guard(316, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque317() { return kona_legacy_guard(317, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque318() { return kona_legacy_guard(318, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque319() { return kona_legacy_guard(319, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque320() { return kona_legacy_guard(320, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque321() { return kona_legacy_abstract(321); }
 virtual uintptr_t opaque322() { return kona_legacy_abstract(322); }
 virtual uintptr_t opaque323() { return kona_legacy_guard(323, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque324() { return kona_legacy_guard(324, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque325() { return kona_legacy_guard(325, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque326() { return kona_legacy_guard(326, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque327() { return kona_legacy_guard(327, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque328() { return kona_legacy_guard(328, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque329() { return kona_legacy_abstract(329); }
 virtual uintptr_t opaque330() { return kona_legacy_guard(330, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque331() { return kona_legacy_guard(331, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque332() { return kona_legacy_guard(332, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque333() { return kona_legacy_guard(333, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque334() { return kona_legacy_guard(334, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque335() { return kona_legacy_guard(335, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque336() { return kona_legacy_guard(336, (uintptr_t)__builtin_return_address(0)); }
 virtual uintptr_t opaque337() { return kona_legacy_guard(337, (uintptr_t)__builtin_return_address(0)); }
};
static_assert(sizeof(IOMobileFramebufferLegacy) == 0x1660, "8796 legacy framebuffer object size");
static_assert(338 == 168 + 170, "8796 vtable slot count");
static_assert(sizeof(IOMobileFramebufferLegacy::kAbstractSlots)/sizeof(unsigned) == 9, "8796 pure slot count");
