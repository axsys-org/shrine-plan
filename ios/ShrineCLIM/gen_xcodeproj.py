#!/usr/bin/env python3
"""Generates a clean, self-contained Xcode project ShrineCLIM.xcodeproj
supporting BOTH arm64 iphonesimulator (Metal 3.2) and arm64 iphoneos (Metal 4.0)."""
from pathlib import Path
import json
import os

APP_DIR = Path(__file__).resolve().parent
REPO_DIR = APP_DIR.parent.parent
ENKI_DIR = str(Path(os.environ.get("ENKI_DIR", str(REPO_DIR.parent / "enki-three"))).resolve())
NOGFX_DIR = str(Path(os.environ.get("NOGFX_DIR", str(REPO_DIR.parent / "no-gfx"))).resolve())
DEVELOPMENT_TEAM = os.environ.get("DEVELOPMENT_TEAM", "9SPG2MB8RK")
TEAM_LINE = f'\n\t\t\t\tDEVELOPMENT_TEAM = {DEVELOPMENT_TEAM};' if DEVELOPMENT_TEAM else ""
PROJ_DIR = APP_DIR / "ShrineCLIM.xcodeproj"
SCHEME_DIR = PROJ_DIR / "xcshareddata" / "xcschemes"
PROJ_DIR.mkdir(parents=True, exist_ok=True)
SCHEME_DIR.mkdir(parents=True, exist_ok=True)

PBXPROJ = r"""// !$*UTF8*$!
{
	archiveVersion = 1;
	classes = {
	};
	objectVersion = 56;
	objects = {

/* Begin PBXBuildFile section */
		100000010000000000000001 /* ShrineApp.mm in Sources */ = {isa = PBXBuildFile; fileRef = 200000010000000000000001 /* ShrineApp.mm */; };
		100000020000000000000001 /* clim-ios.bundle in Resources */ = {isa = PBXBuildFile; fileRef = 200000020000000000000001 /* clim-ios.bundle */; };
		100000030000000000000001 /* shrine_widgets_gc.cpp in Sources */ = {isa = PBXBuildFile; fileRef = 200000050000000000000001 /* shrine_widgets_gc.cpp */; };
		100000040000000000000001 /* shrine_widgets_abi.cpp in Sources */ = {isa = PBXBuildFile; fileRef = 200000060000000000000001 /* shrine_widgets_abi.cpp */; };
		100000050000000000000001 /* shrine_widgets_vm.cpp in Sources */ = {isa = PBXBuildFile; fileRef = 200000070000000000000001 /* shrine_widgets_vm.cpp */; };
		100000060000000000000001 /* shrine_widgets_layout.cpp in Sources */ = {isa = PBXBuildFile; fileRef = 200000080000000000000001 /* shrine_widgets_layout.cpp */; };
		100000070000000000000001 /* ShrineWidgetsHost.mm in Sources */ = {isa = PBXBuildFile; fileRef = 200000090000000000000001 /* ShrineWidgetsHost.mm */; };
		100000110000000000000001 /* shrine_widgets_gc.cpp in Sources */ = {isa = PBXBuildFile; fileRef = 200000050000000000000001 /* shrine_widgets_gc.cpp */; };
		100000120000000000000001 /* shrine_widgets_abi.cpp in Sources */ = {isa = PBXBuildFile; fileRef = 200000060000000000000001 /* shrine_widgets_abi.cpp */; };
		100000130000000000000001 /* shrine_widgets_vm.cpp in Sources */ = {isa = PBXBuildFile; fileRef = 200000070000000000000001 /* shrine_widgets_vm.cpp */; };
		100000140000000000000001 /* shrine_widgets_layout.cpp in Sources */ = {isa = PBXBuildFile; fileRef = 200000080000000000000001 /* shrine_widgets_layout.cpp */; };
		100000150000000000000001 /* ShrineWidgetsHost.mm in Sources */ = {isa = PBXBuildFile; fileRef = 200000090000000000000001 /* ShrineWidgetsHost.mm */; };
		100000160000000000000001 /* ShrineWidgetsLayoutTests.mm in Sources */ = {isa = PBXBuildFile; fileRef = 200000100000000000000001 /* ShrineWidgetsLayoutTests.mm */; };
/* End PBXBuildFile section */

/* Begin PBXFileReference section */
		200000010000000000000001 /* ShrineApp.mm */ = {isa = PBXFileReference; lastKnownFileType = sourcecode.cpp.objcpp; path = ShrineApp.mm; sourceTree = "<group>"; };
		200000020000000000000001 /* clim-ios.bundle */ = {isa = PBXFileReference; lastKnownFileType = file; name = "clim-ios.bundle"; path = "../build/clim-ios.bundle"; sourceTree = "<group>"; };
		200000030000000000000001 /* Info.plist */ = {isa = PBXFileReference; lastKnownFileType = text.plist.xml; path = Info.plist; sourceTree = "<group>"; };
		200000040000000000000001 /* ShrineCLIM.app */ = {isa = PBXFileReference; explicitFileType = wrapper.application; includeInIndex = 0; path = ShrineCLIM.app; sourceTree = BUILT_PRODUCTS_DIR; };
		200000050000000000000001 /* shrine_widgets_gc.cpp */ = {isa = PBXFileReference; lastKnownFileType = sourcecode.cpp.cpp; name = shrine_widgets_gc.cpp; path = "../src/widgets/shrine_widgets_gc.cpp"; sourceTree = "<group>"; };
		200000060000000000000001 /* shrine_widgets_abi.cpp */ = {isa = PBXFileReference; lastKnownFileType = sourcecode.cpp.cpp; name = shrine_widgets_abi.cpp; path = "../src/widgets/shrine_widgets_abi.cpp"; sourceTree = "<group>"; };
		200000070000000000000001 /* shrine_widgets_vm.cpp */ = {isa = PBXFileReference; lastKnownFileType = sourcecode.cpp.cpp; name = shrine_widgets_vm.cpp; path = "../src/widgets/shrine_widgets_vm.cpp"; sourceTree = "<group>"; };
		200000080000000000000001 /* shrine_widgets_layout.cpp */ = {isa = PBXFileReference; lastKnownFileType = sourcecode.cpp.cpp; name = shrine_widgets_layout.cpp; path = "../src/widgets/shrine_widgets_layout.cpp"; sourceTree = "<group>"; };
		200000090000000000000001 /* ShrineWidgetsHost.mm */ = {isa = PBXFileReference; lastKnownFileType = sourcecode.cpp.objcpp; name = ShrineWidgetsHost.mm; path = "../src/widgets/ShrineWidgetsHost.mm"; sourceTree = "<group>"; };
		200000100000000000000001 /* ShrineWidgetsLayoutTests.mm */ = {isa = PBXFileReference; lastKnownFileType = sourcecode.cpp.objcpp; name = ShrineWidgetsLayoutTests.mm; path = "../src/widgets/ShrineWidgetsLayoutTests.mm"; sourceTree = "<group>"; };
		200000110000000000000001 /* ShrineCLIMWidgetsTests.xctest */ = {isa = PBXFileReference; explicitFileType = wrapper.cfbundle; includeInIndex = 0; path = ShrineCLIMWidgetsTests.xctest; sourceTree = BUILT_PRODUCTS_DIR; };
/* End PBXFileReference section */

/* Begin PBXFrameworksBuildPhase section */
		300000010000000000000001 /* Frameworks */ = {
			isa = PBXFrameworksBuildPhase;
			buildActionMask = 2147483647;
			files = (
			);
			runOnlyForDeploymentPostprocessing = 0;
		};
		300000020000000000000001 /* Frameworks */ = {
			isa = PBXFrameworksBuildPhase;
			buildActionMask = 2147483647;
			files = (
			);
			runOnlyForDeploymentPostprocessing = 0;
		};
/* End PBXFrameworksBuildPhase section */

/* Begin PBXGroup section */
		400000010000000000000001 = {
			isa = PBXGroup;
			children = (
				200000010000000000000001 /* ShrineApp.mm */,
				200000050000000000000001 /* shrine_widgets_gc.cpp */,
				200000060000000000000001 /* shrine_widgets_abi.cpp */,
				200000070000000000000001 /* shrine_widgets_vm.cpp */,
				200000080000000000000001 /* shrine_widgets_layout.cpp */,
				200000090000000000000001 /* ShrineWidgetsHost.mm */,
				200000100000000000000001 /* ShrineWidgetsLayoutTests.mm */,
				200000020000000000000001 /* clim-ios.bundle */,
				200000030000000000000001 /* Info.plist */,
				400000020000000000000001 /* Products */,
			);
			sourceTree = "<group>";
		};
		400000020000000000000001 /* Products */ = {
			isa = PBXGroup;
			children = (
				200000040000000000000001 /* ShrineCLIM.app */,
				200000110000000000000001 /* ShrineCLIMWidgetsTests.xctest */,
			);
			name = Products;
			sourceTree = "<group>";
		};
/* End PBXGroup section */

/* Begin PBXNativeTarget section */
		500000010000000000000001 /* ShrineCLIM */ = {
			isa = PBXNativeTarget;
			buildConfigurationList = 600000020000000000000001 /* Build configuration list for PBXNativeTarget "ShrineCLIM" */;
			buildPhases = (
				700000010000000000000001 /* Sources */,
				300000010000000000000001 /* Frameworks */,
				700000020000000000000001 /* Resources */,
				700000030000000000000001 /* Copy Platform Metal Shader & Fonts */,
			);
			buildRules = (
			);
			dependencies = (
			);
			name = ShrineCLIM;
			productName = ShrineCLIM;
			productReference = 200000040000000000000001 /* ShrineCLIM.app */;
			productType = "com.apple.product-type.application";
		};
		500000020000000000000001 /* ShrineCLIMWidgetsTests */ = {
			isa = PBXNativeTarget;
			buildConfigurationList = 600000030000000000000001 /* Build configuration list for PBXNativeTarget "ShrineCLIMWidgetsTests" */;
			buildPhases = (
				700000040000000000000001 /* Sources */,
				300000020000000000000001 /* Frameworks */,
			);
			buildRules = (
			);
			dependencies = (
			);
			name = ShrineCLIMWidgetsTests;
			productName = ShrineCLIMWidgetsTests;
			productReference = 200000110000000000000001 /* ShrineCLIMWidgetsTests.xctest */;
			productType = "com.apple.product-type.bundle.unit-test";
		};
/* End PBXNativeTarget section */

/* Begin PBXProject section */
		800000010000000000000001 /* Project object */ = {
			isa = PBXProject;
			attributes = {
				BuildIndependentTargetsInParallel = 1;
				LastUpgradeCheck = 1600;
			};
			buildConfigurationList = 600000010000000000000001 /* Build configuration list for PBXProject "ShrineCLIM" */;
			compatibilityVersion = "Xcode 14.0";
			developmentRegion = en;
			hasScannedForEncodings = 0;
			knownRegions = (
				en,
			);
			mainGroup = 400000010000000000000001;
			productRefGroup = 400000020000000000000001 /* Products */;
			projectDirPath = "";
			projectRoot = "";
			targets = (
				500000010000000000000001 /* ShrineCLIM */,
				500000020000000000000001 /* ShrineCLIMWidgetsTests */,
			);
		};
/* End PBXProject section */

/* Begin PBXResourcesBuildPhase section */
		700000020000000000000001 /* Resources */ = {
			isa = PBXResourcesBuildPhase;
			buildActionMask = 2147483647;
			files = (
				100000020000000000000001 /* clim-ios.bundle in Resources */,
			);
			runOnlyForDeploymentPostprocessing = 0;
		};
/* End PBXResourcesBuildPhase section */

/* Begin PBXShellScriptBuildPhase section */
		700000030000000000000001 /* Copy Platform Metal Shader & Fonts */ = {
			isa = PBXShellScriptBuildPhase;
			alwaysOutOfDate = 1;
			buildActionMask = 2147483647;
			files = (
			);
			inputPaths = (
			);
			name = "Copy Platform Metal Shader & Fonts";
			outputPaths = (
			);
			runOnlyForDeploymentPostprocessing = 0;
			shellPath = /bin/bash;
			shellScript = "set -euo pipefail\nRES=\"${TARGET_BUILD_DIR}/${UNLOCALIZED_RESOURCES_FOLDER_PATH}\"\nmkdir -p \"$RES/foil/clim/fonts\"\ncp -f \"${PROJECT_DIR}/../../src/foil/clim/fonts/sans.ttf\" \"$RES/foil/clim/fonts/\"\ncp -f \"${PROJECT_DIR}/../../src/foil/clim/fonts/serif.ttf\" \"$RES/foil/clim/fonts/\"\ncp -f \"${PROJECT_DIR}/../../src/foil/clim/fonts/mono.ttf\" \"$RES/foil/clim/fonts/\"\ncp -f \"${PROJECT_DIR}/../../src/foil/clim/fonts/hebrew.ttf\" \"$RES/foil/clim/fonts/\"\nif [[ \"${PLATFORM_NAME}\" == \"iphonesimulator\" ]]; then\n  cp -f \"${PROJECT_DIR}/../build/sim/medium.metallib\" \"$RES/medium.metallib\"\nelse\n  cp -f \"${PROJECT_DIR}/../build/device/medium.metallib\" \"$RES/medium.metallib\"\nfi\n";
		};
/* End PBXShellScriptBuildPhase section */

/* Begin PBXSourcesBuildPhase section */
		700000010000000000000001 /* Sources */ = {
			isa = PBXSourcesBuildPhase;
			buildActionMask = 2147483647;
			files = (
				100000010000000000000001 /* ShrineApp.mm in Sources */,
				100000030000000000000001 /* shrine_widgets_gc.cpp in Sources */,
				100000040000000000000001 /* shrine_widgets_abi.cpp in Sources */,
				100000050000000000000001 /* shrine_widgets_vm.cpp in Sources */,
				100000060000000000000001 /* shrine_widgets_layout.cpp in Sources */,
				100000070000000000000001 /* ShrineWidgetsHost.mm in Sources */,
			);
			runOnlyForDeploymentPostprocessing = 0;
		};
		700000040000000000000001 /* Sources */ = {
			isa = PBXSourcesBuildPhase;
			buildActionMask = 2147483647;
			files = (
				100000110000000000000001 /* shrine_widgets_gc.cpp in Sources */,
				100000120000000000000001 /* shrine_widgets_abi.cpp in Sources */,
				100000130000000000000001 /* shrine_widgets_vm.cpp in Sources */,
				100000140000000000000001 /* shrine_widgets_layout.cpp in Sources */,
				100000150000000000000001 /* ShrineWidgetsHost.mm in Sources */,
				100000160000000000000001 /* ShrineWidgetsLayoutTests.mm in Sources */,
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
				IPHONEOS_DEPLOYMENT_TARGET = 26.0;
				SDKROOT = iphoneos;
				SUPPORTED_PLATFORMS = "iphoneos iphonesimulator";
				TARGETED_DEVICE_FAMILY = "1,2";
			};
			name = Debug;
		};
		900000020000000000000001 /* Release */ = {
			isa = XCBuildConfiguration;
			buildSettings = {
				ALWAYS_SEARCH_USER_PATHS = NO;
				CLANG_CXX_LANGUAGE_STANDARD = "c++20";
				CLANG_ENABLE_OBJC_ARC = YES;
				IPHONEOS_DEPLOYMENT_TARGET = 26.0;
				SDKROOT = iphoneos;
				SUPPORTED_PLATFORMS = "iphoneos iphonesimulator";
				TARGETED_DEVICE_FAMILY = "1,2";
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
					"$(PROJECT_DIR)/../src",
					"$(PROJECT_DIR)/../src/widgets",
					"$(PROJECT_DIR)/../shims",
					"$(PROJECT_DIR)/../build/aot",
					"__NOGFX_DIR__/include",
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
					"-lclim_aot",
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
				PRODUCT_BUNDLE_IDENTIFIER = io.shrine.clim;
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
					"$(PROJECT_DIR)/../src",
					"$(PROJECT_DIR)/../src/widgets",
					"$(PROJECT_DIR)/../shims",
					"$(PROJECT_DIR)/../build/aot",
					"__NOGFX_DIR__/include",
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
					"-lclim_aot",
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
				PRODUCT_BUNDLE_IDENTIFIER = io.shrine.clim;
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
					"$(PROJECT_DIR)/../src",
					"$(PROJECT_DIR)/../src/widgets",
					"$(PROJECT_DIR)/../shims",
					"$(PROJECT_DIR)/../build/aot",
					"__NOGFX_DIR__/include",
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
					"-lclim_aot",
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
				PRODUCT_BUNDLE_IDENTIFIER = io.shrine.clim.tests;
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
					"$(PROJECT_DIR)/../src",
					"$(PROJECT_DIR)/../src/widgets",
					"$(PROJECT_DIR)/../shims",
					"$(PROJECT_DIR)/../build/aot",
					"__NOGFX_DIR__/include",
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
					"-lclim_aot",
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
				PRODUCT_BUNDLE_IDENTIFIER = io.shrine.clim.tests;
				PRODUCT_NAME = "$(TARGET_NAME)";
				SUPPORTED_PLATFORMS = "iphoneos iphonesimulator";
				TARGETED_DEVICE_FAMILY = "1,2";
			};
			name = Release;
		};
/* End XCBuildConfiguration section */

/* Begin XCConfigurationList section */
		600000010000000000000001 /* Build configuration list for PBXProject "ShrineCLIM" */ = {
			isa = XCConfigurationList;
			buildConfigurations = (
				900000010000000000000001 /* Debug */,
				900000020000000000000001 /* Release */,
			);
			defaultConfigurationIsVisible = 0;
			defaultConfigurationName = Release;
		};
		600000020000000000000001 /* Build configuration list for PBXNativeTarget "ShrineCLIM" */ = {
			isa = XCConfigurationList;
			buildConfigurations = (
				900000030000000000000001 /* Debug */,
				900000040000000000000001 /* Release */,
			);
			defaultConfigurationIsVisible = 0;
			defaultConfigurationName = Release;
		};
		600000030000000000000001 /* Build configuration list for PBXNativeTarget "ShrineCLIMWidgetsTests" */ = {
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
	rootObject = 800000010000000000000001 /* Project object */;
}
"""

SCHEME = """<?xml version="1.0" encoding="UTF-8"?>
<Scheme LastUpgradeVersion = "1600" version = "1.7">
   <BuildAction parallelizeBuildables = "YES" buildImplicitDependencies = "YES">
      <BuildActionEntries>
         <BuildActionEntry buildForTesting = "YES" buildForRunning = "YES" buildForProfiling = "YES" buildForArchiving = "YES" buildForAnalyzing = "YES">
            <BuildableReference BuildableIdentifier = "primary" BlueprintIdentifier = "500000010000000000000001" BuildableName = "ShrineCLIM.app" BlueprintName = "ShrineCLIM" ReferencedContainer = "container:ShrineCLIM.xcodeproj"/>
         </BuildActionEntry>
         <BuildActionEntry buildForTesting = "YES" buildForRunning = "NO" buildForProfiling = "NO" buildForArchiving = "NO" buildForAnalyzing = "NO">
            <BuildableReference BuildableIdentifier = "primary" BlueprintIdentifier = "500000020000000000000001" BuildableName = "ShrineCLIMWidgetsTests.xctest" BlueprintName = "ShrineCLIMWidgetsTests" ReferencedContainer = "container:ShrineCLIM.xcodeproj"/>
         </BuildActionEntry>
      </BuildActionEntries>
   </BuildAction>
   <TestAction buildConfiguration = "Debug" selectedDebuggerIdentifier = "Xcode.DebuggerFoundation.Debugger.LLDB" selectedLauncherIdentifier = "Xcode.DebuggerFoundation.Launcher.LLDB" shouldUseLaunchSchemeArgsEnv = "YES">
      <Testables>
         <TestableReference skipped = "NO">
            <BuildableReference BuildableIdentifier = "primary" BlueprintIdentifier = "500000020000000000000001" BuildableName = "ShrineCLIMWidgetsTests.xctest" BlueprintName = "ShrineCLIMWidgetsTests" ReferencedContainer = "container:ShrineCLIM.xcodeproj"/>
         </TestableReference>
      </Testables>
   </TestAction>
   <LaunchAction buildConfiguration = "Release" selectedDebuggerIdentifier = "Xcode.DebuggerFoundation.Debugger.LLDB" selectedLauncherIdentifier = "Xcode.DebuggerFoundation.Launcher.LLDB" launchStyle = "0" useCustomWorkingDirectory = "NO" ignoresPersistentStateOnLaunch = "NO" debugDocumentVersioning = "YES" enableGPUFrameCaptureMode = "3" enableGPUValidationMode = "1" allowLocationSimulation = "YES">
      <BuildableProductRunnable runnableDebuggingMode = "0">
         <BuildableReference BuildableIdentifier = "primary" BlueprintIdentifier = "500000010000000000000001" BuildableName = "ShrineCLIM.app" BlueprintName = "ShrineCLIM" ReferencedContainer = "container:ShrineCLIM.xcodeproj"/>
      </BuildableProductRunnable>
   </LaunchAction>
</Scheme>
"""

PBXPROJ = (
    PBXPROJ.replace("__ENKI_DIR__", ENKI_DIR)
    .replace("__NOGFX_DIR__", NOGFX_DIR)
    .replace("__TEAM_LINE__", TEAM_LINE)
)

(PROJ_DIR / "project.pbxproj").write_text(PBXPROJ)
(SCHEME_DIR / "ShrineCLIM.xcscheme").write_text(SCHEME)
print(f"Generated {PROJ_DIR}")
