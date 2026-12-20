{
  description = "logos-storage-ui v2 — Sandboxed Qt-free C++20 storage_ui_backend + QML UI (.lgx v1) for Logos Basecamp";

  inputs = {
    # logos-sdk-cpp master 7b55e84: generated clients carry their contract root and schema response
    # (`route_request()`, since 30b904e), request keys are 128 random bits (G339), and the route lease
    # (`RouteLease`, on logos-sdk-common 3686c61: docs/ROUTE-LEASE.md) keeps the route. logos-sdk-common
    # is the one it pins.
    logos-sdk-cpp.url = "github:logos-co/logos-sdk-cpp/7b55e8460867f928dcba8763bdfc63502c25f1cc";
    logos-sdk-common.follows = "logos-sdk-cpp/logos-sdk-common";
    # No `inputs.logos-sdk-common.follows` on core: core's nimble-deps guard holds logos-sdk-common at its
    # nimble.lock (v0.1.11, e701e580), so core keeps the one its own flake.lock holds (e701e580) while the
    # SDK and the clients take 3686c61 through logos-sdk-cpp (e701e580..3686c61: README,
    # docs/ROUTE-LEASE.md, lcn_conform.nim and testing/* only). The follow comes back once core's lock
    # moves to a common at or after 3686c61 (after the core hold lifts).
    logos-core-nim = {
      url = "github:logos-co/logos-core-nim/d8f754ccd553f42e6cd0d87668da932daf3e7cbb";
    };
    logos-view-module = {
      url = "github:logos-co/logos-view-module/logos-core-nim";
      flake = false;
    };
    logos-view-module-runtime = {
      url = "github:logos-co/logos-view-module-runtime/logos-core-nim";
      flake = false;
    };
    logos-module-builder = {
      url = "github:logos-co/logos-module-builder/3675b41531c641433eb9d1bb4b40f22e900faccb";
      inputs.logos-sdk-cpp.follows = "logos-sdk-cpp";
      inputs.logos-sdk-common.follows = "logos-sdk-common";
      inputs.logos-core-nim.follows = "logos-core-nim";
      inputs.logos-view-module-v2.follows = "logos-view-module";
      inputs.logos-view-module-runtime-v2.follows = "logos-view-module-runtime";
    };
    nixpkgs.follows = "logos-sdk-cpp/nixpkgs";
  };

  outputs =
    {
      self,
      nixpkgs,
      logos-sdk-common,
      logos-sdk-cpp,
      logos-core-nim,
      logos-view-module,
      logos-view-module-runtime,
      logos-module-builder,
    }:
    let
      inherit (nixpkgs) lib;
      systems = [
        "aarch64-darwin"
        "x86_64-linux"
        "aarch64-linux"
      ];
      forAllSystems = f: lib.genAttrs systems f;

      perSystem =
        system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
          isDarwin = pkgs.stdenv.hostPlatform.isDarwin;
          ext = if isDarwin then "dylib" else "so";
          stdenv = if isDarwin then pkgs.llvmPackages_21.stdenv else pkgs.gcc15Stdenv;

          lcnCommon = logos-sdk-common.packages.${system}.lcn-common;
          logosSdkCpp = logos-sdk-cpp.packages.${system}.logos-sdk-cpp;
          mkLogosUiLgxPackage = logos-module-builder.lib.mkLogosUiLgxPackageFor system;
          mkLogosAppLgxPackage = logos-module-builder.lib.mkLogosAppLgxPackageFor system;

          storageFetchCddl = "${logos-sdk-common}/logos_sdk_common/contracts/lcn_storage_fetch.cddl";
          metricsSourceCddl = "${logos-sdk-common}/logos_sdk_common/contracts/lcn_metrics_source.cddl";
          lcnUiModelCddl = "${logos-view-module}/contracts/lcn_ui_model.cddl";

          # `storage_module` v3 client headers. The client carries the contract's root and the
          # `logos.schema_response` its routes need (`StorageModuleClient::route_request()`).
          clientHeaders = pkgs.runCommand "storage-ui-client-headers"
            {
              nativeBuildInputs = [
                lcnCommon
                logosSdkCpp
              ];
            }
            ''
              set -euo pipefail
              mkdir -p $out

              lcn-common describe \
                --interface:${storageFetchCddl} \
                --interface:${metricsSourceCddl} \
                --out:$out \
                ${./contracts/external/storage_module.cddl}

              logos-cpp-gen render $out/storage_module.lcnbd --out:$out
              logos-cpp-gen client $out/storage_module.lcnbd --out:$out

              test -s $out/storage_module_client.hpp
            '';

          # Legacy Stage 2 signed `.lgx` v1 package built via `mkLogosUiLgxPackage`
          # (kept intact until Phase 6 under `[D32]`).
          storageUiLgx = mkLogosUiLgxPackage {
            packageName = "logos-storage-ui";
            version = "4.0.0";
            src = ./.;
            moduleName = "storage_ui_backend";
            libName = "storage_ui_backend";
            contractFile = ./contracts/storage_ui_backend.cddl;
            supportFiles = [ lcnUiModelCddl ];
            qmlDir = ./src/qml;
            iconsDir = ./src/icons;
            appMeta = {
              display_name = "Storage";
              description = "Logos Storage UI for Logos Basecamp on logos-core-nim";
              category = "storage";
              main_qml = "Main.qml";
              icon = "storage.png";
              backend_module = "storage_ui_backend";
              intent_actions = [ "storage.open_cid" ];
              min_basecamp_version = "2.0.0";
            };
            cmakeFlags = [
              "-DLOGOS_CLIENTS_DIR=${clientHeaders}"
            ];
            devSign = true;
            runConform = true;
          };

          # Phase 5 B2 (`qt-host.presentation.1`, [G1280]): Qt6-free multi-module `.lgx` package
          # containing `storage_ui_backend` + `storage_ui_view` with deterministic format-1 stub,
          # `logos-qml-check --view-dir`, mandatory `<view>/backend.{lcnbd,schema.cbor}` [B2-C1],
          # and `lcn-pkg verify`.
          storageAppLgx = mkLogosAppLgxPackage {
            packageName = "logos-storage-ui";
            version = "4.0.0";
            src = ./.;
            moduleName = "storage_ui_backend";
            libName = "storage_ui_backend";
            contractFile = ./contracts/storage_ui_backend.cddl;
            supportFiles = [ lcnUiModelCddl ];
            viewModuleName = "storage_ui_view";
            qmlDir = ./src/qml;
            iconsDir = ./src/icons;
            entry = "Main.qml";
            title = "Storage";
            icon = "storage.png";
            cmakeFlags = [
              "-DLOGOS_CLIENTS_DIR=${clientHeaders}"
            ];
            devSign = true;
            runConform = true;
          };

          # Extract contract root of `storage_ui_backend.cddl`
          contractRoot = pkgs.runCommand "storage-ui-backend-root" { nativeBuildInputs = [ pkgs.python3 ]; } ''
            mkdir -p $out
            python3 - "${storageUiLgx.generated}/storage_ui_backend_types.h" "LOGOS_DOCUMENT_storage_ui_ROOT" "$out/storage_ui_backend.root" <<'PY'
            import re, sys
            text = open(sys.argv[1]).read()
            prefix = sys.argv[2]
            words = [re.search(rf"#define {prefix}_{i} 0x([0-9a-fA-F]+)ULL", text).group(1).zfill(16) for i in range(4)]
            open(sys.argv[3], "w").write("".join(words).lower())
            PY
          '';

          # C++20 unit + C ABI contract test suite (mock storage_module dispatch, chunked upload/download,
          # CborListSource manifest/transfer updates, SNS calls, frozen root check, and dlopen C ABI check).
          unitAndContractTests = stdenv.mkDerivation {
            name = "storage-ui-backend-tests";
            dontUnpack = true;
            buildPhase = ''
              set -eo pipefail
              c++ -std=c++20 -O2 -fvisibility=hidden -Wall -Wextra -Wpedantic -Werror -pthread \
                -I${./src} \
                -I${logosSdkCpp}/include \
                -I${logos-view-module}/include \
                -I${storageUiLgx.generated} \
                -I${clientHeaders} \
                -o test_storage_ui_backend \
                ${./tests/test_storage_ui_backend.cpp} \
                ${./src/storage_ui_engine.cpp} \
                ${lib.optionalString (!isDarwin) "-ldl"}
              ./test_storage_ui_backend "${storageUiLgx}/lib/libstorage_ui_backend.${ext}" | tee report.txt
              grep -q 'STORAGE_UI_BACKEND_TESTS_OK' report.txt
              # The client on the SDK's lease, against a Runtime Control whose routes end.
              c++ -std=c++20 -O2 -fvisibility=hidden -Wall -Wextra -Wpedantic -Werror -Wno-missing-field-initializers \
                -pthread \
                -I${./src} \
                -I${./tests} \
                -I${logosSdkCpp}/include \
                -I${logos-view-module}/include \
                -I${clientHeaders} \
                -o test_route_lease \
                ${./tests/test_route_lease.cpp} \
                ${./src/logos_storage_client.cpp}
              ./test_route_lease | tee -a report.txt
              grep -q 'STORAGE_ROUTE_LEASE_TESTS_OK' report.txt
            '';
            installPhase = ''
              mkdir -p $out
              cp report.txt $out/
            '';
          };

          # The view's JavaScript rules, under Qt's own test runner (offscreen): `UploadPick.js` reads the
          # shell's `fileId`, an answer without one is an error, and a failed pick is said in words.
          # No new dependency (planning, 2026-12-10): `qmltestrunner` is `qt6.qtdeclarative` from the nixpkgs
          # this flake already follows (logos-sdk-cpp's), and it is in this check's closure only. The package
          # carries no Qt; the shell supplies it at run time.
          qmlTests = pkgs.runCommand "storage-ui-qml-tests" {
            nativeBuildInputs = [ pkgs.qt6.qtdeclarative ];
          } ''
            set -euo pipefail
            export HOME=$TMPDIR QT_QPA_PLATFORM=offscreen
            export QT_PLUGIN_PATH=${pkgs.qt6.qtbase}/${pkgs.qt6.qtbase.qtPluginPrefix}
            export QML_IMPORT_PATH=${pkgs.qt6.qtdeclarative}/${pkgs.qt6.qtbase.qtQmlPrefix}
            mkdir -p work/src work/tests
            cp -r ${./src/qml} work/src/qml
            cp -r ${./tests/qml} work/tests/qml
            qmltestrunner -input work/tests/qml -import "$QML_IMPORT_PATH" 2>&1 | tee report.txt
            grep -q '^Totals: [0-9]* passed, 0 failed' report.txt
            mkdir -p $out
            cp report.txt $out/
          '';

          lgxVerifyCheck = pkgs.runCommand "storage-ui-lgx-verify-check" { } ''
            set -euo pipefail
            mkdir -p $out
            test -s "${storageUiLgx}/logos-storage-ui-4.0.0.lgx"
            test -s "${storageUiLgx}/verify-report.txt"
            test -s "${storageUiLgx}/conform-report.txt"
            test -s "${storageUiLgx}/qmltypes/storage_ui_backend.qmltypes"
            test -s "${storageUiLgx}/qmltypes/qmldir"
            grep -q 'package: logos-storage-ui 4.0.0' "${storageUiLgx}/verify-report.txt"
            grep -q 'module: storage_ui_backend' "${storageUiLgx}/verify-report.txt"
            grep -q 'name: "StorageUiBackendReplica"' "${storageUiLgx}/qmltypes/storage_ui_backend.qmltypes"
            grep -q 'name: "StorageUiBackendManifestsListModel"' "${storageUiLgx}/qmltypes/storage_ui_backend.qmltypes"
            grep -q 'name: "StorageUiBackendTransfersListModel"' "${storageUiLgx}/qmltypes/storage_ui_backend.qmltypes"
            {
              echo "storage_ui_backend.root: $(cat ${contractRoot}/storage_ui_backend.root)"
              cat "${storageUiLgx}/verify-report.txt"
              echo "---"
              cat "${storageUiLgx}/conform-report.txt"
              echo "PASSED storage-ui-lgx-verify-check"
            } | tee "$out/report.txt"
          '';

          # Phase 5 B2 multi-module `.lgx` verification: signed `.lgx` (`lcn-pkg verify`),
          # `lcn-conform`, untouched format-1 stub digest, mandatory `<view>/backend.{lcnbd,schema.cbor}`
          # [B2-C1], `logos-qml-check --view-dir`, and `ViewTextArea` in `DebugPopup.qml` [B2-C2].
          appLgxVerifyCheck = pkgs.runCommand "storage-ui-app-lgx-verify-check"
            {
              nativeBuildInputs = [
                storageAppLgx.lcnViewKit
                storageAppLgx.lcnViewStub
                pkgs.b3sum
              ];
            }
            ''
              set -euo pipefail
              mkdir -p $out
              test -s "${storageAppLgx}/logos-storage-ui-4.0.0.lgx"
              test -s "${storageAppLgx}/verify-report.txt"
              test -s "${storageAppLgx}/conform-report.txt"
              grep -q 'package: logos-storage-ui 4.0.0' "${storageAppLgx}/verify-report.txt"
              grep -q 'module: storage_ui_backend' "${storageAppLgx}/verify-report.txt"
              grep -q 'module: storage_ui_view' "${storageAppLgx}/verify-report.txt"
              ! grep -q '^\[FAIL\]' "${storageAppLgx}/conform-report.txt"

              vdir="$(find "${storageAppLgx}/staged/variants" -mindepth 1 -maxdepth 1 -type d | head -n 1)"
              vid="$(basename "$vdir")"
              case "$vid" in
                linux-x86_64) stubPlat="linux-x86_64"; stubExt="so" ;;
                linux-aarch64) stubPlat="linux-aarch64"; stubExt="so" ;;
                darwin-aarch64) stubPlat="darwin-arm64"; stubExt="dylib" ;;
                *) echo "unexpected variant id: $vid" >&2; exit 1 ;;
              esac

              want="$(lcn-viewstub digest --format 1 --platform "$stubPlat" storage_ui_view)"
              got="$(b3sum --no-names "$vdir/lib/libstorage_ui_view.view.$stubExt")"
              [ "$want" = "$got" ] || { echo "stub digest mismatch: $got != $want" >&2; exit 1; }

              cmp "$vdir/storage_ui_view/backend.lcnbd" "${storageAppLgx.generated}/storage_ui_backend.lcnbd"
              cmp "$vdir/storage_ui_view/backend.schema.cbor" "${storageAppLgx.generated}/storage_ui_backend.schema.cbor"
              test -f "$vdir/storage_ui_view/Main.qml"
              test -f "$vdir/storage_ui_view/storage.png"
              test -f "$vdir/storage_ui_view/view.cbor"
              test -f "$vdir/storage_ui_view/assets/badge-alpha.png"

              # [B2-C2, G1167] Ensure DebugPopup uses Logos.ViewKit ViewTextArea (zero bare TextArea).
              grep -q '^import Logos\.ViewKit$' "$vdir/storage_ui_view/DebugPopup.qml"
              grep -q 'ViewTextArea {' "$vdir/storage_ui_view/DebugPopup.qml"
              ! grep -qE '(^|[^A-Za-z0-9_])TextArea\s*\{' "$vdir/storage_ui_view/DebugPopup.qml"

              logos-qml-check --view-dir "$vdir/storage_ui_view"

              {
                echo "storage_ui_view stub digest ($stubPlat): $got"
                cat "${storageAppLgx}/verify-report.txt"
                echo "---"
                cat "${storageAppLgx}/conform-report.txt"
                echo "PASSED storage-ui-app-lgx-verify-check"
              } | tee "$out/report.txt"
            '';
        in
        {
          packages = {
            logos-storage-ui = storageUiLgx;
            app-lgx = storageAppLgx;
            default = storageUiLgx;
            inherit clientHeaders contractRoot;
          };
          checks = {
            lgx-verify = lgxVerifyCheck;
            app-lgx-verify = appLgxVerifyCheck;
            lcn-conform = storageUiLgx.backendModule.conformCheck;
            unit-and-contract-tests = unitAndContractTests;
            qml-tests = qmlTests;
            default = pkgs.runCommand "logos-storage-ui-all-checks" { } ''
              mkdir -p $out
              cat "${lgxVerifyCheck}/report.txt" > "$out/report.txt"
              cat "${appLgxVerifyCheck}/report.txt" >> "$out/report.txt"
              cat "${unitAndContractTests}/report.txt" >> "$out/report.txt"
              cat "${qmlTests}/report.txt" >> "$out/report.txt"
            '';
          };
        };

      bySystem = forAllSystems perSystem;
    in
    {
      packages = forAllSystems (s: bySystem.${s}.packages);
      checks = forAllSystems (s: bySystem.${s}.checks);
    };
}
