param([ValidateSet('raftkv','raftkvtest','raftkv5')] [string] $Project='raftkv')
Set-Location "$PSScriptRoot/.."
$file = if ($Project -eq 'raftkv5') { 'five.yaml' } else { 'compose.yaml' }
if ((Read-Host "Type DELETE $Project to permanently erase its cluster volumes") -ceq "DELETE $Project") {
    docker compose -f $file -p $Project down -v
}
