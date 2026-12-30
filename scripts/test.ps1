$ErrorActionPreference = 'Stop'
Set-Location "$PSScriptRoot/.."
docker build --target test -t raftkv-test .
if ($LASTEXITCODE) { throw 'Build failed' }
docker run --rm raftkv-test
if ($LASTEXITCODE) { throw 'Unit tests failed' }
docker compose -p raftkvtest up -d --build --wait
if ($LASTEXITCODE) { throw 'Cluster failed' }
python scripts/fault_test.py
if ($LASTEXITCODE) { throw 'Fault tests failed' }
