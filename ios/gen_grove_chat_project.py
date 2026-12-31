#!/usr/bin/env python3
"""Generates the minimal standalone Xcode project ios/ShrineGroveChat/ShrineGroveChat.xcodeproj.

Links ONLY:
  - grove-chat-ios.bundle (grove-chat-contract + grove-chat-client + mesa ONLY, zero server code)
  - libgrove_chat_aot.a + libenki_mesa.a + libenki.a + libplan.a + libaxsys.a
  - Generic UIKit widgets host (ios/src/widgets/) — zero Metal shaders or ShrineMetalView!
"""
import os
from pathlib import Path

IOS_DIR = Path(__file__).resolve().parent
REPO_DIR = IOS_DIR.parent
APP_DIR = IOS_DIR / "ShrineGroveChat"
PROJ_DIR = APP_DIR / "ShrineGroveChat.xcodeproj"
SCHEME_DIR = PROJ_DIR / "xcshareddata" / "xcschemes"

ENKI_DIR = os.environ.get("ENKI_DIR", str((REPO_DIR.parent / "enki-three").resolve()))
DEV_TEAM = os.environ.get("DEVELOPMENT_TEAM", "").strip()
TEAM_LINE = f"\n\t\t\t\tDEVELOPMENT_TEAM = {DEV_TEAM};" if DEV_TEAM else ""

PBXPROJ = r"""// !$*UTF8*$!
{
	archiveVersion = 1;
	classes = {
	};
	objectVersion = 56;
	objects = {

/* Begin PBXBuildFile section */
		100000010000000000000001 /* ShrineGroveChatApp.mm in Sources */ = {isa = PBXBuildFile; fileRef = 200000010000000000000001 /* ShrineGroveChatApp.mm */; };
		100000020000000000000001 /* grove-chat-ios.bundle in Resources */ = {isa = PBXBuildFile; fileRef = 200000020000000000000001 /* grove-chat-ios.bundle */; };
		100000030000000000000001 /* shrine_widgets_gc.cpp in Sources */ = {isa = PBXBuildFile; fileRef = 200000030000000000000001 /* shrine_widgets_gc.cpp */; };
		100000040000000000000001 /* shrine_widgets_abi.cpp in Sources */ = {isa = PBXBuildFile; fileRef = 200000040000000000000001 /* shrine_widgets_abi.cpp */; };
		100000050000000000000001 /* shrine_widgets_vm.cpp in Sources */ = {isa = PBXBuildFile; fileRef = 200000050000000000000001 /* shrine_widgets_vm.cpp */; };
		100000060000000000000001 /* shrine_widgets_layout.cpp in Sources */ = {isa = PBXBuildFile; fileRef = 200000060000000000000001 /* shrine_widgets_layout.cpp */; };
		100000070000000000000001 /* ShrineWidgetsHost.mm in Sources */ = {isa = PBXBuildFile; fileRef = 200000070000000000000001 /* ShrineWidgetsHost.mm */; };
		100000080000000000000001 /* shrine_widgets_gc.cpp in Sources */ = {isa = PBXBuildFile; fileRef = 200000030000000000000001 /* shrine_widgets_gc.cpp */; };
		100000090000000000000001 /* shrine_widgets_abi.cpp in Sources */ = {isa = PBXBuildFile; fileRef = 200000040000000000000001 /* shrine_widgets_abi.cpp */; };
		1000000A0000000000000001 /* shrine_widgets_vm.cpp in Sources */ = {isa = PBXBuildFile; fileRef = 200000050000000000000001 /* shrine_widgets_vm.cpp */; };
		1000000B0000000000000001 /* shrine_widgets_layout.cpp in Sources */ = {isa = PBXBuildFile; fileRef = 200000060000000000000001 /* shrine_widgets_layout.cpp */; };
		1000000C0000000000000001 /* ShrineWidgetsHost.mm in Sources */ = {isa = PBXBuildFile; fileRef = 200000070000000000000001 /* ShrineWidgetsHost.mm */; };
		1000000D0000000000000001 /* ShrineGroveChatE2ETests.mm in Sources */ = {isa = PBXBuildFile; fileRef = 200000080000000000000001 /* ShrineGroveChatE2ETests.mm */; };
/* End PBXBuildFile section */

/* Begin PBXFileReference section */
		200000010000000000000001 /* ShrineGroveChatApp.mm */ = {isa = PBXFileReference; lastKnownFileType = sourcecode.cpp.objcpp; path = ShrineGroveChatApp.mm; sourceTree = "<group>"; };
		200000020000000000000001 /* grove-chat-ios.bundle */ = {isa = PBXFileReference; lastKnownFileType = file; name = "grove-chat-ios.bundle"; path = "../build/grove-chat-ios.bundle"; sourceTree = "<group>"; };
		200000030000000000000001 /* shrine_widgets_gc.cpp */ = {isa = PBXFileReference; lastKnownFileType = sourcecode.cpp.cpp; name = shrine_widgets_gc.cpp; path = "../src/widgets/shrine_widgets_gc.cpp"; sourceTree = "<group>"; };
		200000040000000000000001 /* shrine_widgets_abi.cpp */ = {isa = PBXFileReference; lastKnownFileType = sourcecode.cpp.cpp; name = shrine_widgets_abi.cpp; path = "../src/widgets/shrine_widgets_abi.cpp"; sourceTree = "<group>"; };
		200000050000000000000001 /* shrine_widgets_vm.cpp */ = {isa = PBXFileReference; lastKnownFileType = sourcecode.cpp.cpp; name = shrine_widgets_vm.cpp; path = "../src/widgets/shrine_widgets_vm.cpp"; sourceTree = "<group>"; };
		200000060000000000000001 /* shrine_widgets_layout.cpp */ = {isa = PBXFileReference; lastKnownFileType = sourcecode.cpp.cpp; name = shrine_widgets_layout.cpp; path = "../src/widgets/shrine_widgets_layout.cpp"; sourceTree = "<group>"; };
		200000070000000000000001 /* ShrineWidgetsHost.mm */ = {isa = PBXFileReference; lastKnownFileType = sourcecode.cpp.objcpp; name = ShrineWidgetsHost.mm; path = "../src/widgets/ShrineWidgetsHost.mm"; sourceTree = "<group>"; };
		200000080000000000000001 /* ShrineGroveChatE2ETests.mm */ = {isa = PBXFileReference; lastKnownFileType = sourcecode.cpp.objcpp; path = ShrineGroveChatE2ETests.mm; sourceTree = "<group>"; };
		200000090000000000000001 /* Info.plist */ = {isa = PBXFileReference; lastKnownFileType = text.plist.xml; path = Info.plist; sourceTree = "<group>"; };
		2000000A0000000000000001 /* ShrineGroveChat.app */ = {isa = PBXFileReference; explicitFileType = wrapper.application; includeInIndex = 0; path = ShrineGroveChat.app; sourceTree = BUILT_PRODUCTS_DIR; };
		2000000B0000000000000001 /* ShrineGroveChatTests.xctest */ = {isa = PBXFileReference; explicitFileType = wrapper.cfbundle; includeInIndex = 0; path = ShrineGroveChatTests.xctest; sourceTree = BUILT_PRODUCTS_DIR; };
/* End PBXFileReference section */

/* Begin PBXFrameworksBuildPhase section */
		300000010000000000000001 /* Frameworks */ = {isa = PBXFrameworksBuildPhase; buildActionMask = 2147483647; files = (); runOnlyForDeploymentPostprocessing = 0; };
		300000020000000000000001 /* Frameworks */ = {isa = PBXFrameworksBuildPhase; buildActionMask = 2147483647; files = (); runOnlyForDeploymentPostprocessing = 0; };
/* End PBXFrameworksBuildPhase section */

/* Begin PBXGroup section */
		400000010000000000000001 = {
			isa = PBXGroup;
			children = (
				400000020000000000000001 /* Sources */,
				400000030000000000000001 /* Products */,
			);
			sourceTree = "<group>";
		};
		400000020000000000000001 /* Sources */ = {
			isa = PBXGroup;
			children = (
				200000010000000000000001 /* ShrineGroveChatApp.mm */,
				200000020000000000000001 /* grove-chat-ios.bundle */,
				200000030000000000000001 /* shrine_widgets_gc.cpp */,
				200000040000000000000001 /* shrine_widgets_abi.cpp */,
				200000050000000000000001 /* shrine_widgets_vm.cpp */,
				200000060000000000000001 /* shrine_widgets_layout.cpp */,
				200000070000000000000001 /* ShrineWidgetsHost.mm */,
				200000080000000000000001 /* ShrineGroveChatE2ETests.mm */,
				200000090000000000000001 /* Info.plist */,
			);
			name = Sources;
			sourceTree = "<group>";
		};
		400000030000000000000001 /* Products */ = {
			isa = PBXGroup;
			children = (
				2000000A0000000000000001 /* ShrineGroveChat.app */,
				2000000B0000000000000001 /* ShrineGroveChatTests.xctest */,
			);
			name = Products;
			sourceTree = "<group>";
		};
/* End PBXGroup section */

/* Begin PBXNativeTarget section */
		500000010000000000000001 /* ShrineGroveChat */ = {
			isa = PBXNativeTarget;
			buildConfigurationList = 800000020000000000000001 /* Build configuration list for PBXNativeTarget "ShrineGroveChat" */;
			buildPhases = (
				600000010000000000000001 /* Sources */,
				300000010000000000000001 /* Frameworks */,
				700000010000000000000001 /* Resources */,
			);
			buildRules = ();
			dependencies = ();
			name = ShrineGroveChat;
			productName = ShrineGroveChat;
			productReference = 2000000A0000000000000001 /* ShrineGroveChat.app */;
			productType = "com.apple.product-type.application";
		};
		500000020000000000000001 /* ShrineGroveChatTests */ = {
			isa = PBXNativeTarget;
			buildConfigurationList = 800000030000000000000001 /* Build configuration list for PBXNativeTarget "ShrineGroveChatTests" */;
			buildPhases = (
				600000020000000000000001 /* Sources */,
				300000020000000000000001 /* Frameworks */,
			);
			buildRules = ();
			dependencies = ();
			name = ShrineGroveChatTests;
			productName = ShrineGroveChatTests;
			productReference = 2000000B0000000000000001 /* ShrineGroveChatTests.xctest */;
			productType = "com.apple.product-type.bundle.unit-test";
		};
/* End PBXNativeTarget section */

/* Begin PBXProject section */
		000000010000000000000001 /* Project object */ = {
			isa = PBXProject;
			attributes = {
				BuildIndependentTargetsInParallel = 1;
				LastUpgradeCheck = 2600;
			};
			buildConfigurationList = 800000010000000000000001 /* Build configuration list for PBXProject "ShrineGroveChat" */;
			compatibilityVersion = "Xcode 14.0";
			developmentRegion = en;
			hasScannedForEncodings = 0;
			knownRegions = (en);
			mainGroup = 400000010000000000000001;
			productRefGroup = 400000030000000000000001 /* Products */;
			projectDirPath = "";
			projectRoot = "";
			targets = (
				500000010000000000000001 /* ShrineGroveChat */,
				500000020000000000000001 /* ShrineGroveChatTests */,
			);
		};
/* End PBXProject section */

/* Begin PBXResourcesBuildPhase section */
		700000010000000000000001 /* Resources */ = {
			isa = PBXResourcesBuildPhase;
			buildActionMask = 2147483647;
			files = (
				100000020000000000000001 /* grove-chat-ios.bundle in Resources */,
			);
			runOnlyForDeploymentPostprocessing = 0;
		};
/* End PBXResourcesBuildPhase section */

/* Begin PBXSourcesBuildPhase section */
		600000010000000000000001 /* Sources */ = {
			isa = PBXSourcesBuildPhase;
			buildActionMask = 2147483647;
			files = (
				100000010000000000000001 /* ShrineGroveChatApp.mm in Sources */,
				100000030000000000000001 /* shrine_widgets_gc.cpp in Sources */,
				100000040000000000000001 /* shrine_widgets_abi.cpp in Sources */,
				100000050000000000000001 /* shrine_widgets_vm.cpp in Sources */,
				100000060000000000000001 /* shrine_widgets_layout.cpp in Sources */,
				100000070000000000000001 /* ShrineWidgetsHost.mm in Sources */,
			);
			runOnlyForDeploymentPostprocessing = 0;
		};
		600000020000000000000001 /* Sources */ = {
			isa = PBXSourcesBuildPhase;
			buildActionMask = 2147483647;
			files = (
				100000080000000000000001 /* shrine_widgets_gc.cpp in Sources */,
				100000090000000000000001 /* shrine_widgets_abi.cpp in Sources */,
				1000000A0000000000000001 /* shrine_widgets_vm.cpp in Sources */,
				1000000B0000000000000001 /* shrine_widgets_layout.cpp in Sources */,
				1000000C0000000000000001 /* ShrineWidgetsHost.mm in Sources */,
				1000000D0000000000000001 /* ShrineGroveChatE2ETests.mm in Sources */,
			);
			runOnlyForDeploymentPostprocessing = 0;
		};
/* End PBXSourcesBuildPhase section */

/* Begin XCBuildConfiguration section */
		900000010000000000000001 /* Debug */ = {
			isa = XCBuildConfiguration;
			buildSettings = {
				ALWAYS_SEARCH_USER_PATHS = NO;
				CLANG_CXX_LANGUAGE_STANDARD = "c++20";
				CLANG_ENABLE_OBJC_ARC = YES;
				GCC_OPTIMIZATION_LEVEL = 0;
				IPHONEOS_DEPLOYMENT_TARGET = 26.0;
				SDKROOT = iphoneos;
			};
			name = Debug;
		};
		900000020000000000000001 /* Release */ = {
			isa = XCBuildConfiguration;
			buildSettings = {
				ALWAYS_SEARCH_USER_PATHS = NO;
				CLANG_CXX_LANGUAGE_STANDARD = "c++20";
				CLANG_ENABLE_OBJC_ARC = YES;
				GCC_OPTIMIZATION_LEVEL = 2;
				IPHONEOS_DEPLOYMENT_TARGET = 26.0;
				SDKROOT = iphoneos;
			};
			name = Release;
		};
		900000030000000000000001 /* Debug */ = {
			isa = XCBuildConfiguration;
			buildSettings = {
				ARCHS = arm64;
				CLANG_CXX_LANGUAGE_STANDARD = "c++20";
				CLANG_ENABLE_OBJC_ARC = YES;
				CODE_SIGN_STYLE = Automatic;__TEAM_LINE__
				GCC_PREPROCESSOR_DEFINITIONS = (
					"PL_AOT=1",
					"$(inherited)",
				);
				HEADER_SEARCH_PATHS = (
					"$(PROJECT_DIR)/../src/widgets",
					"$(PROJECT_DIR)/../build/aot-grove-chat",
					"__ENKI_DIR__/pkg/axsys/include",
					"__ENKI_DIR__/pkg/plan/include",
					"__ENKI_DIR__/pkg/enki/include",
				);
				INFOPLIST_FILE = Info.plist;
				IPHONEOS_DEPLOYMENT_TARGET = 26.0;
				"LIBRARY_SEARCH_PATHS[sdk=iphoneos*]" = (
					"$(PROJECT_DIR)/../build/device/lib",
					"$(PROJECT_DIR)/../deps/device/lib",
				);
				"LIBRARY_SEARCH_PATHS[sdk=iphonesimulator*]" = (
					"$(PROJECT_DIR)/../build/sim/lib",
					"$(PROJECT_DIR)/../deps/sim/lib",
				);
				OTHER_LDFLAGS = (
					"-lenki",
					"-lenki_mesa",
					"-lgrove_chat_aot",
					"-lplan",
					"-laxsys",
					"-lnogfx",
					"-lshrine_font_hb",
					"-lshrine_input_uikit",
					"-lharfbuzz",
					"-lfreetype",
					"-lgmp",
					"-llmdb",
					"-lsodium",
					"-lblake3",
					"-lsecp256k1",
					"-licucore",
					"-lc++",
					"-framework",
					"UIKit",
					"-framework",
					"Foundation",
					"-framework",
					"CoreGraphics",
					"-framework",
					"Metal",
					"-framework",
					"QuartzCore",
				);
				PRODUCT_BUNDLE_IDENTIFIER = io.shrine.grovechat;
				PRODUCT_NAME = "$(TARGET_NAME)";
				SUPPORTED_PLATFORMS = "iphoneos iphonesimulator";
				TARGETED_DEVICE_FAMILY = "1,2";
			};
			name = Debug;
		};
		900000040000000000000001 /* Release */ = {
			isa = XCBuildConfiguration;
			buildSettings = {
				ARCHS = arm64;
				CLANG_CXX_LANGUAGE_STANDARD = "c++20";
				CLANG_ENABLE_OBJC_ARC = YES;
				CODE_SIGN_STYLE = Automatic;__TEAM_LINE__
				GCC_PREPROCESSOR_DEFINITIONS = (
					"PL_AOT=1",
					"$(inherited)",
				);
				HEADER_SEARCH_PATHS = (
					"$(PROJECT_DIR)/../src/widgets",
					"$(PROJECT_DIR)/../build/aot-grove-chat",
					"__ENKI_DIR__/pkg/axsys/include",
					"__ENKI_DIR__/pkg/plan/include",
					"__ENKI_DIR__/pkg/enki/include",
				);
				INFOPLIST_FILE = Info.plist;
				IPHONEOS_DEPLOYMENT_TARGET = 26.0;
				"LIBRARY_SEARCH_PATHS[sdk=iphoneos*]" = (
					"$(PROJECT_DIR)/../build/device/lib",
					"$(PROJECT_DIR)/../deps/device/lib",
				);
				"LIBRARY_SEARCH_PATHS[sdk=iphonesimulator*]" = (
					"$(PROJECT_DIR)/../build/sim/lib",
					"$(PROJECT_DIR)/../deps/sim/lib",
				);
				OTHER_LDFLAGS = (
					"-lenki",
					"-lenki_mesa",
					"-lgrove_chat_aot",
					"-lplan",
					"-laxsys",
					"-lnogfx",
					"-lshrine_font_hb",
					"-lshrine_input_uikit",
					"-lharfbuzz",
					"-lfreetype",
					"-lgmp",
					"-llmdb",
					"-lsodium",
					"-lblake3",
					"-lsecp256k1",
					"-licucore",
					"-lc++",
					"-framework",
					"UIKit",
					"-framework",
					"Foundation",
					"-framework",
					"CoreGraphics",
					"-framework",
					"Metal",
					"-framework",
					"QuartzCore",
				);
				PRODUCT_BUNDLE_IDENTIFIER = io.shrine.grovechat;
				PRODUCT_NAME = "$(TARGET_NAME)";
				SUPPORTED_PLATFORMS = "iphoneos iphonesimulator";
				TARGETED_DEVICE_FAMILY = "1,2";
			};
			name = Release;
		};
		900000050000000000000001 /* Debug */ = {
			isa = XCBuildConfiguration;
			buildSettings = {
				ARCHS = arm64;
				CLANG_CXX_LANGUAGE_STANDARD = "c++20";
				CLANG_ENABLE_OBJC_ARC = YES;
				CODE_SIGN_STYLE = Automatic;__TEAM_LINE__
				GENERATE_INFOPLIST_FILE = YES;
				GCC_PREPROCESSOR_DEFINITIONS = (
					"PL_AOT=1",
					"$(inherited)",
				);
				HEADER_SEARCH_PATHS = (
					"$(PROJECT_DIR)/../src/widgets",
					"$(PROJECT_DIR)/../build/aot-grove-chat",
					"__ENKI_DIR__/pkg/axsys/include",
					"__ENKI_DIR__/pkg/plan/include",
					"__ENKI_DIR__/pkg/enki/include",
				);
				IPHONEOS_DEPLOYMENT_TARGET = 26.0;
				"LIBRARY_SEARCH_PATHS[sdk=iphoneos*]" = (
					"$(PROJECT_DIR)/../build/device/lib",
					"$(PROJECT_DIR)/../deps/device/lib",
				);
				"LIBRARY_SEARCH_PATHS[sdk=iphonesimulator*]" = (
					"$(PROJECT_DIR)/../build/sim/lib",
					"$(PROJECT_DIR)/../deps/sim/lib",
				);
				OTHER_LDFLAGS = (
					"-lenki",
					"-lenki_mesa",
					"-lgrove_chat_aot",
					"-lplan",
					"-laxsys",
					"-lnogfx",
					"-lshrine_font_hb",
					"-lshrine_input_uikit",
					"-lharfbuzz",
					"-lfreetype",
					"-lgmp",
					"-llmdb",
					"-lsodium",
					"-lblake3",
					"-lsecp256k1",
					"-licucore",
					"-lc++",
					"-framework",
					"XCTest",
					"-framework",
					"UIKit",
					"-framework",
					"Foundation",
					"-framework",
					"CoreGraphics",
					"-framework",
					"Metal",
					"-framework",
					"QuartzCore",
				);
				PRODUCT_BUNDLE_IDENTIFIER = io.shrine.grovechat.tests;
				PRODUCT_NAME = "$(TARGET_NAME)";
				SUPPORTED_PLATFORMS = "iphoneos iphonesimulator";
				TARGETED_DEVICE_FAMILY = "1,2";
			};
			name = Debug;
		};
		900000060000000000000001 /* Release */ = {
			isa = XCBuildConfiguration;
			buildSettings = {
				ARCHS = arm64;
				CLANG_CXX_LANGUAGE_STANDARD = "c++20";
				CLANG_ENABLE_OBJC_ARC = YES;
				CODE_SIGN_STYLE = Automatic;__TEAM_LINE__
				GENERATE_INFOPLIST_FILE = YES;
				GCC_PREPROCESSOR_DEFINITIONS = (
					"PL_AOT=1",
					"$(inherited)",
				);
				HEADER_SEARCH_PATHS = (
					"$(PROJECT_DIR)/../src/widgets",
					"$(PROJECT_DIR)/../build/aot-grove-chat",
					"__ENKI_DIR__/pkg/axsys/include",
					"__ENKI_DIR__/pkg/plan/include",
					"__ENKI_DIR__/pkg/enki/include",
				);
				IPHONEOS_DEPLOYMENT_TARGET = 26.0;
				"LIBRARY_SEARCH_PATHS[sdk=iphoneos*]" = (
					"$(PROJECT_DIR)/../build/device/lib",
					"$(PROJECT_DIR)/../deps/device/lib",
				);
				"LIBRARY_SEARCH_PATHS[sdk=iphonesimulator*]" = (
					"$(PROJECT_DIR)/../build/sim/lib",
					"$(PROJECT_DIR)/../deps/sim/lib",
				);
				OTHER_LDFLAGS = (
					"-lenki",
					"-lenki_mesa",
					"-lgrove_chat_aot",
					"-lplan",
					"-laxsys",
					"-lnogfx",
					"-lshrine_font_hb",
					"-lshrine_input_uikit",
					"-lharfbuzz",
					"-lfreetype",
					"-lgmp",
					"-llmdb",
					"-lsodium",
					"-lblake3",
					"-lsecp256k1",
					"-licucore",
					"-lc++",
					"-framework",
					"XCTest",
					"-framework",
					"UIKit",
					"-framework",
					"Foundation",
					"-framework",
					"CoreGraphics",
					"-framework",
					"Metal",
					"-framework",
					"QuartzCore",
				);
				PRODUCT_BUNDLE_IDENTIFIER = io.shrine.grovechat.tests;
				PRODUCT_NAME = "$(TARGET_NAME)";
				SUPPORTED_PLATFORMS = "iphoneos iphonesimulator";
				TARGETED_DEVICE_FAMILY = "1,2";
			};
			name = Release;
		};
/* End XCBuildConfiguration section */

/* Begin XCConfigurationList section */
		800000010000000000000001 /* Build configuration list for PBXProject "ShrineGroveChat" */ = {
			isa = XCConfigurationList;
			buildConfigurations = (
				900000010000000000000001 /* Debug */,
				900000020000000000000001 /* Release */,
			);
			defaultConfigurationIsVisible = 0;
			defaultConfigurationName = Release;
		};
		800000020000000000000001 /* Build configuration list for PBXNativeTarget "ShrineGroveChat" */ = {
			isa = XCConfigurationList;
			buildConfigurations = (
				900000030000000000000001 /* Debug */,
				900000040000000000000001 /* Release */,
			);
			defaultConfigurationIsVisible = 0;
			defaultConfigurationName = Release;
		};
		800000030000000000000001 /* Build configuration list for PBXNativeTarget "ShrineGroveChatTests" */ = {
			isa = XCConfigurationList;
			buildConfigurations = (
				900000050000000000000001 /* Debug */,
				900000060000000000000001 /* Release */,
			);
			defaultConfigurationIsVisible = 0;
			defaultConfigurationName = Release;
		};
/* End XCConfigurationList section */

	};
	rootObject = 000000010000000000000001 /* Project object */;
}
"""

SCHEME = r"""<?xml version="1.0" encoding="UTF-8"?>
<Scheme LastUpgradeVersion = "2600" version = "1.7">
   <BuildAction parallelizeBuildables = "YES" buildImplicitDependencies = "YES">
      <BuildActionEntries>
         <BuildActionEntry buildForTesting = "YES" buildForRunning = "YES" buildForProfiling = "YES" buildForArchiving = "YES" buildForAnalyzing = "YES">
            <BuildableReference BuildableIdentifier = "primary" BlueprintIdentifier = "500000010000000000000001" BuildableName = "ShrineGroveChat.app" BlueprintName = "ShrineGroveChat" ReferencedContainer = "container:ShrineGroveChat.xcodeproj"/>
         </BuildActionEntry>
         <BuildActionEntry buildForTesting = "YES" buildForRunning = "NO" buildForProfiling = "NO" buildForArchiving = "NO" buildForAnalyzing = "NO">
            <BuildableReference BuildableIdentifier = "primary" BlueprintIdentifier = "500000020000000000000001" BuildableName = "ShrineGroveChatTests.xctest" BlueprintName = "ShrineGroveChatTests" ReferencedContainer = "container:ShrineGroveChat.xcodeproj"/>
         </BuildActionEntry>
      </BuildActionEntries>
   </BuildAction>
   <TestAction buildConfiguration = "Debug" selectedDebuggerIdentifier = "Xcode.DebuggerFoundation.Debugger.LLDB" selectedLauncherIdentifier = "Xcode.DebuggerFoundation.Launcher.LLDB" shouldUseLaunchSchemeArgsEnv = "YES">
      <Testables>
         <TestableReference skipped = "NO">
            <BuildableReference BuildableIdentifier = "primary" BlueprintIdentifier = "500000020000000000000001" BuildableName = "ShrineGroveChatTests.xctest" BlueprintName = "ShrineGroveChatTests" ReferencedContainer = "container:ShrineGroveChat.xcodeproj"/>
         </TestableReference>
      </Testables>
   </TestAction>
   <LaunchAction buildConfiguration = "Release" selectedDebuggerIdentifier = "Xcode.DebuggerFoundation.Debugger.LLDB" selectedLauncherIdentifier = "Xcode.DebuggerFoundation.Launcher.LLDB" launchStyle = "0" useCustomWorkingDirectory = "NO" ignoresPersistentStateOnLaunch = "NO" debugDocumentVersioning = "YES" debugServiceExtension = "internal" allowLocationSimulation = "YES">
      <BuildableProductRunnable runnableDebuggingMode = "0">
         <BuildableReference BuildableIdentifier = "primary" BlueprintIdentifier = "500000010000000000000001" BuildableName = "ShrineGroveChat.app" BlueprintName = "ShrineGroveChat" ReferencedContainer = "container:ShrineGroveChat.xcodeproj"/>
      </BuildableProductRunnable>
   </LaunchAction>
   <ArchiveAction buildConfiguration = "Release" revealArchiveInOrganizer = "YES"/>
</Scheme>
"""

PBXPROJ = PBXPROJ.replace("__ENKI_DIR__", ENKI_DIR).replace("__TEAM_LINE__", TEAM_LINE)
PROJ_DIR.mkdir(parents=True, exist_ok=True)
SCHEME_DIR.mkdir(parents=True, exist_ok=True)
(PROJ_DIR / "project.pbxproj").write_text(PBXPROJ)
(SCHEME_DIR / "ShrineGroveChat.xcscheme").write_text(SCHEME)
print(f"Generated {PROJ_DIR} (io.shrine.grovechat)")
