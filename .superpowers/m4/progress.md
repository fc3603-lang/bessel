# Execution ledger — plan: docs/superpowers/plans/2026-11-08-bessel-m4-implementation-plan.md

Scope: user repeatedcontinue and requestedcontinueuntilallowance. M3 finalized125CPP+19CLI fourconfigs17/17, audit0, independentreviewclosed. M4 follows existingchosenJUCE+LogicAU/CubaseVST3 route. Localpreflight .superpowers/m4/local-preflight.md; Logic11.2installed, noCubasefound, JUCEabsentbeforeacquisition.
Ruling: existingapprovedplatformdesign and repeateddirectinstructiontoexecute supply approachauthority; avoidrepeatingquestions/approvalforroutineinternalbuildchoices. Engineeringdecisionsmarkeddesignercalls, noapprovalofpublishing/licensepayment/deviceinstallationinferred.
Ruling: noGitmetadata; usebaseline85files copiedbeforeM4 changes, .superpowers/m4/baseline-source + outputs/validation/m4-2026-11-08/baseline.json. NeverinitializeGit/fabricatecommit.
Ruling: JUCE9.0.5 officiallatestreleaseAPIverified2026-11-08, commitd60b7a78030661574a615b586d9325ba7a7fa7dd. Sourceofficialcodeload downloadedwithsandboxnetworkapproval, archiveSHA8237b2976871982eb9107fd67b576d95bf02355d99540a0127c4e7c001ecd9f5,24964726bytes,5828members, safeextractedunderbuild/dependencies. Acquisitionjsonrecorded; noinstall/launch/device/publish.
Ruling: JUCEAGPLv3/commercialduallicencefromactualLICENSE.md, bundledSDKVST3.8.0MITfromSBOM+license. Privatebuildonly; noautomaticBESSELlicensechange/distribution/commercialentitlementclaim.
Preflight: Task1 audiohostAPI consumedbyTask3, immutablePOD/signaturesinplan; Task2 BusLayout/HostClock consumedbyTask3, freezeheaderbeforeprocessorwork. CMakeownerroot; do not editCMakewhileworkersbuild. Independentworkersown disjointsource/testpaths andseparatebuilddirs.
- [ ] Task1 coreaudiohostvalues/audioappliedidentity.
- [ ] Task2 dependencylock/bus/clock.
- [ ] Task3 realJUCEprocessor/state/hostparameters.
- [ ] Task4 isolatedformatproducts/defaultclosedStandalone.
- [ ] Task5 verification/review/docs; fullM4requiresactualhostevidence, cannotmarkcompletefrombuilds.

Task2 rootdependencygate: genuine3case red ->3casegreen via capture-run; initialredentryfailedmissingtests/desktopdirectory (exit2, notbehavior), fixedentrythenrealstubred3failures. All5194sourcefiles fingerprint7f405694fc46c102722c05cc1c0ea8152d5a0bfecdf7fc703b0a35dcb4ded9ae enforced by verify-juce.py; CMake optin verifiesandneverdownloads. Notyetdesktopconfigured/built.

Preflight table:
| Tasks | Shared interface/files | Finding / ruling |
|1->3|HostValueEvent/process/audioApplied|Freeze exact POD API in task1brief; Task3 starts actual engineintegration after Task1freeze. Existing calls compatibletrailingarg.|
|2->3|BusLayout/MappedBuses/HostClock|ExactheaderAPIin task2brief; Task3 waitsfreeze. reset(position=0) added for explicitseek/overflowtest; no productpolicychange.|
|3state->3processor|HostState variant/chunk/hostvalues|Separateownedcodecfiles, fixedvariant/headerformat/coherence in task3-statebrief; actualprocessor consumesafterfreeze.|
|1/2|engine.hpp included byneutraltypes|Task2andstateworker compileimmutableoverlaycapturedbeforeTask1, onlytypesusedunchanged; parentlatercompilesrealheaders.|
|all|topCMake/allocationprobe|RootfrozeCMakebeforeworkerbuild; probeoperatorsmovedunchangedtosupportcpp, existingprocess3casesbuild/test0. Do notincludeGUI/depsincoredefault.|
|1own|tests/API|Matches blockboundaryhostvalues, revision/sequence, bounds; noimplicitnonRTcall.|
|2own|tests/API|Puremapper/clock standardlibrary, noactualhost/tempoDSPclaims.|
|3own|tests/API|Chunkconfiguredvsappliedtypedvariant avoidsfakegeneration; processor testsmustproveactualfirstsound.|
|4own|tests/device|Customapp defaultclosed, simulatedbackendonlystate evidence; actualformat/host separate.|
|5own|verification|M3evidenceimmutable; M4codechangesrequirefreshmatrix. Host/deviceunavailabledoesnotjustifyM4overallcomplete.|
Ruling: independentTask1core, Task2newhostneutral andTask3newchunk use disjointownedfiles/frozenheaderoverlay andseparatecompilepaths; parallelismallowedbyuserAGENTS andproactivedelegation, avoidinggenericsequentialskillrestrictionbecauseactualconflictsremoved. Costifwrongcaughtbycombinedintegrationbuild, notclaimindependentpassascombinedpass.

Task3state Ruling: magicASCII BESSELHS has8bytes; briefnotationBESSELHS8correctednotliteral9bytes. Header74bytes, versionoffset8/kind9/SHA10..73.

Task1reviewPASSspec+quality (task-1-review.md), sixsourcehashes/logsmatch; currentrootCMake/probeformat changed afterworkerhistorical18/18 so parentcombinedDebug19/19at07:43 exit0 includesrealaux/permuted-inplace/monoToStereo coreaudio9hostcontractcases. Addedstd-onlyHostState targetafterfreeze12casesnextbuild. Task2contractisolateddefault/Release/ASan7/7, actualheadercombinedrunroot9/9. Task3processorbriefnowdefinedwithnoeditor, hostcache/gate/latency/initialwarmup constraints; sourceownedworker, rootCMake/adapters/Standalone.
