{
  description = "logos-storage-ui v2 — Sandboxed Qt-free C++20 storage_ui_backend + QML UI (.lgx v1) for Logos Basecamp";

  inputs = {
    logos-sdk-common.url = "github:logos-co/logos-sdk-common/e701e580de3b497ed4d1d22a11bc7292c000124c";
    logos-sdk-cpp = {
      url = "github:logos-co/logos-sdk-cpp/25e33c3eb0cb4cb97b3d798373dee7a791fa68ff";
      inputs.logos-sdk-common.follows = "logos-sdk-common";
    };
    logos-core-nim = {
      url = "github:logos-co/logos-core-nim/d8f754ccd553f42e6cd0d87668da932daf3e7cbb";
      inputs.logos-sdk-common.follows = "logos-sdk-common";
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
      url = "github:logos-co/logos-module-builder/logos-core-nim";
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

          storageFetchCddl = "${logos-sdk-common}/logos_sdk_common/contracts/lcn_storage_fetch.cddl";
          metricsSourceCddl = "${logos-sdk-common}/logos_sdk_common/contracts/lcn_metrics_source.cddl";
          lcnUiModelCddl = "${logos-view-module}/contracts/lcn_ui_model.cddl";

          # Frozen `storage_module` v2 client headers + embedded `logos.schema_response` CBOR
          # (asserts frozen root `21c2461c37aef74bf882f13d77254f328275215a3225323b5b2953b415f5cf28`).
          clientHeaders = pkgs.runCommand "storage-ui-client-headers"
            {
              nativeBuildInputs = [
                lcnCommon
                logosSdkCpp
                pkgs.python3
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

              python3 - "$out/storage_module_types.h" "LOGOS_DOCUMENT_storage_ROOT" "$out/storage_module.root" <<'PY'
              import re, sys
              text = open(sys.argv[1]).read()
              prefix = sys.argv[2]
              words = [re.search(rf"#define {prefix}_{i} 0x([0-9a-fA-F]+)ULL", text).group(1).zfill(16) for i in range(4)]
              root = "".join(words).lower()
              open(sys.argv[3], "w").write(root)
              expected = "21c2461c37aef74bf882f13d77254f328275215a3225323b5b2953b415f5cf28"
              assert root == expected, f"storage_module root mismatch: {root} != {expected}"
              PY

              python3 ${./tools/embed_schema_cbor.py} \
                ${./contracts/external/storage_module.cddl} \
                $out/storage_module_schema.hpp \
                --namespace storage_ui_schemas \
                --symbol kStorageModuleSchemaCbor \
                --guard LOGOS_STORAGE_UI_STORAGE_MODULE_SCHEMA_HPP \
                --interface lcn.storage_fetch:09f784c92559ee90dcbf3a47248fdaaf64abbfc29b766dc511edbd9587e72429:${storageFetchCddl} \
                --interface lcn.metrics_source:3ada1c27f23d15cce47a06364185cf528b5131f94025a5ba4e66434b4b381cd3:${metricsSourceCddl}

              test -s $out/storage_module_client.hpp
              test -s $out/storage_module_schema.hpp
            '';

          # Canonical signed `.lgx` v1 package built via `mkLogosUiLgxPackage`
          # (runs `lcn-common describe`, `logos-cpp-gen render`, `mkLogosCppModule` + `logos-module-check`,
          # `lcn-conform`, `logos-qt-gen`, `lcn-pkg pack`, and `lcn-pkg verify`).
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
            '';
            installPhase = ''
              mkdir -p $out
              cp report.txt $out/
            '';
          };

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
              echo "storage_module.root: $(cat ${clientHeaders}/storage_module.root)"
              cat "${storageUiLgx}/verify-report.txt"
              echo "---"
              cat "${storageUiLgx}/conform-report.txt"
              echo "PASSED storage-ui-lgx-verify-check"
            } | tee "$out/report.txt"
          '';
        in
        {
          packages = {
            logos-storage-ui = storageUiLgx;
            default = storageUiLgx;
            inherit clientHeaders contractRoot;
          };
          checks = {
            lgx-verify = lgxVerifyCheck;
            lcn-conform = storageUiLgx.backendModule.conformCheck;
            unit-and-contract-tests = unitAndContractTests;
            default = pkgs.runCommand "logos-storage-ui-all-checks" { } ''
              mkdir -p $out
              cat "${lgxVerifyCheck}/report.txt" > "$out/report.txt"
              cat "${unitAndContractTests}/report.txt" >> "$out/report.txt"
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
