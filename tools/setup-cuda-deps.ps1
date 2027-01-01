# Windows PowerShell 5.1 用。明示的に選択された場合だけ呼び出す。
function Install-PortableCuda([Parameter(Mandatory)][string]$Destination) {
    $ErrorActionPreference = 'Stop'
    $ProgressPreference = 'SilentlyContinue'
    $base = 'https://developer.download.nvidia.com/compute/cuda/redist'
    $release = '13.1.1'
    $packages = @('cuda_nvcc', 'libnvvm', 'cuda_cudart', 'cuda_cccl', 'cuda_crt',
                  'cuda_nvml_dev', 'cuda_nvtx', 'cuda_profiler_api')

    function Assert-CudaLayout([string]$Root) {
        $required = @(
            'bin\nvcc.exe', 'bin\nvcc.profile', 'bin\ptxas.exe', 'bin\nvlink.exe',
            'bin\fatbinary.exe', 'bin\bin2c.exe', 'bin\cudafe++.exe',
            'bin\x64\cudart64_13.dll', 'nvvm\bin\cicc.exe', 'nvvm\bin\x64\nvvm64_40_0.dll',
            'nvvm\libdevice\libdevice.10.bc', 'include\cuda_runtime.h',
            'include\cccl\thrust\version.h', 'include\crt\host_config.h',
            'include\nvml.h', 'include\nvtx3\nvToolsExt.h', 'include\cuda_profiler_api.h',
            'lib\x64\cuda.lib', 'lib\x64\cudart.lib', 'lib\x64\cudart_static.lib', 'lib\x64\cudadevrt.lib'
        )
        foreach ($file in $required) {
            $path = Join-Path $Root $file
            if (!(Test-Path -LiteralPath $path -PathType Leaf) -or !(Get-Item -LiteralPath $path).Length) {
                throw "CUDA の構成が不完全です。既存の環境は上書きしません: $path"
            }
        }
    }

    $dest = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination)
    if (Test-Path -LiteralPath $dest) {
        Assert-CudaLayout $dest
        Write-Host "  CUDA 13.1 は配置済みです: $dest"
        return
    }
    $dest = $dest.TrimEnd('\', '/')
    $tar = Join-Path $env:SystemRoot 'System32\tar.exe'
    if (!(Test-Path -LiteralPath $tar -PathType Leaf)) { throw "展開用の tar.exe がありません: $tar" }
    $manifest = Invoke-RestMethod -UseBasicParsing -Uri "$base/redistrib_$release.json" -TimeoutSec 60
    if ($manifest.release_label -ne $release) { throw "CUDA $release の配布情報が不正です" }

    # 配置先と同じボリュームで作成し、全検証後にフォルダー単位で移す。
    $parent = [IO.Directory]::CreateDirectory((Split-Path -Parent $dest)).FullName
    $name = '.ofdx-cuda-' + [guid]::NewGuid().ToString('N')
    $stage = (New-Item -ItemType Directory -Path (Join-Path $parent $name)).FullName
    try {
        $payload = (New-Item -ItemType Directory -Path (Join-Path $stage 'toolkit')).FullName
        $zip = Join-Path $stage 'package.zip'
        foreach ($key in $packages) {
            $package = $manifest.$key.'windows-x86_64'
            $relative = $package.relative_path
            if ($relative -notmatch "^$key/windows-x86_64/$key-windows-x86_64-[0-9.]+-archive\.zip$" -or
                $package.sha256 -notmatch '^[0-9a-f]{64}$') {
                throw "CUDA $release の Windows x64 配布情報が不正です: $key"
            }
            Write-Host "  CUDA $release : $key を取得します"
            Invoke-WebRequest -UseBasicParsing -Uri "$base/$relative" -OutFile $zip -TimeoutSec 600
            if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $package.sha256) {
                throw "CUDA アーカイブの SHA-256 が一致しません: $key"
            }
            # 配布 ZIP 固有の最上位ディレクトリだけを取り除き、共通ツリーへ展開。
            & $tar -xf $zip -C $payload --strip-components 1
            if ($LASTEXITCODE -ne 0) { throw "CUDA アーカイブの展開に失敗しました: $key" }
        }
        Assert-CudaLayout $payload
        # 並行実行で配置先が作られた場合も上書きしない。
        [IO.Directory]::Move($payload, $dest)
        Write-Host "  CUDA 13.1 を配置しました: $dest"
    } finally {
        if ($stage -eq (Join-Path $parent $name)) {
            Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
}
