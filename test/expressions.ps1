# main.cc 依次读取 z、a、t，确认槽位按声明顺序分配。
$slots = Select-String -Path main.s -Pattern 'mov eax, DWORD PTR \[rbp - (\d+)\]' |
    ForEach-Object { $_.Matches[0].Groups[1].Value }
if (($slots -join ',') -ne '8,16,24') {
    throw "Unexpected stack offsets: $slots"
}

# 每个函数体分别交给 KoaCC 和 Clang 编译，运行后对比结果。
$expressions = @(
    '0'
    '2147483647'
    '1 + 2 * 3 - 8 / 4'
    '(1 + 2) * 3'
    '12 - 4 - 3'
    '20 / 5 / 2'
    '20 / (5 / 2)'
    '7 * 3 / 2'
    '12 / 3 * 2'
    '-7 / 3'
    '7 / -3'
    '-7 / -3'
    '+(4 + 2) * -(4 - 6)'
    '2 * (3 + (9 - 6) * 4)'
    '8 / /* divisor */ 2'
    '3 - -2'
    "1 + // comment`r`n 2"
)

$bodies = @($expressions | ForEach-Object { "return $_;" })
$bodies += @(
    'int a = 42; return a;'
    'int z = 4; int a = 3; return z - a;'
    'int a = 10; int b = 20; int c = a + b * 2; return c + a;'
    'int x = -7; int y = 3; return x / y;'
    'int x = 6; int y = (x + 1) * (x - 2); return y - (x + y / x);'
    'int /* name */ m = 2; int n = -m; return +m * -n;'
    'int a=1; a=2; return a;'
    'int a=10; a=a+1; a=a*2; return a;'
    'int z=0; int a=3; z=a; return z;'
    'int a=1; int b=2; a=b=3+4*2; return a*10+b;'
    'int a=0; int b=0; a=b=2+3; int c=(a=a+1)*2; return c+b;'
    'int a=0; int b=0; int c=-5; a=b=c; return a+b;'
    'int a=0; return a=6*7;'
    'int a=0; int b=(a=4)+2; return a*b;'
    'int a=0; ((a))=7; return a;'
    'int x=9; int y=0; x=2*(y=x-1); return x+y;'
    'int x=0; int y=3; int z=5; x=y+(z=12)/2; return x+z;'
    'int a=0; int b=1; b=(a=-7)/3; return b-a;'
    'int a=0; a=1; int b=a+2; a=b; return a;'
)
$names = 'zyxwvutsrqponmlkjihgfedcba'.ToCharArray()
$locals = ($names | ForEach-Object { "int $_ = 1;" }) -join ' '
$bodies += "$locals return $($names -join '+');"

$invalid = @{
    ''                                      = "expected 'int'"
    'intmain(){return 0;}'                 = "expected 'int'"
    'int main2(){return 0;}'               = "expected 'main'"
    'int main(int x){return 0;}'           = "expected ')'"
    'int main() return 0;'                 = "expected '{'"
    'int main(){}'                         = "expected 'return'"
    'int main(){returnValue;}'             = 'expected a variable name'
    'int main(){return 0}'                 = "expected ';'"
    'int main(){return 0;'                 = "expected '}'"
    'int main(){return 0;} int x;'         = 'expected end of file'
    'int main(){return 0;} /*'             = 'unterminated comment'
    'int main(){return ;}'                 = 'expected an integer'
    'int main(){return 1+;}'               = 'expected an integer'
    'int main(){return 2*/3;}'             = 'expected an integer'
    'int main(){return ();}'               = 'expected an integer'
    'int main(){return (1+2;}'             = "expected ')'"
    'int main(){return 1 2;}'              = "expected ';'"
    'int main(){return 1+2);}'             = "expected ';'"
    'int main(){return 1--2;}'             = 'unsupported operator'
    'int main(){return 010;}'              = 'only decimal integers'
    'int main(){return 2147483648;}'       = 'integer out of range'
    'int main(){return 99999999999999999999;}' = 'integer out of range'
    'int main(){return x;}'                   = 'undeclared variable'
    'int main(){int a=b; int b=1; return a;}' = 'undeclared variable'
    'int main(){int a=a+1; return a;}'         = 'variable used in its own initializer'
    'int main(){int a=1; int a=2; return a;}'  = 'redefinition of variable'
    'int main(){int ab=1; return ab;}'         = 'expected a variable name'
    'int main(){int Z=1; return Z;}'           = 'expected a variable name'
    'int main(){int a=1; return aa;}'          = 'expected a variable name'
    'int main(){int a; return 0;}'             = "expected '='"
    'int main(){int a=; return 0;}'            = 'expected an integer'
    'int main(){int a=1 return a;}'            = "expected ';'"
    'int main(){x=2; return 0;}'               = 'undeclared variable'
    'int main(){int a=1; a=b=2; return a;}'    = 'undeclared variable'
    'int main(){int a=1; a=; return a;}'       = 'expected an integer'
    'int main(){int a=1; a=2 return a;}'       = "expected ';'"
    'int main(){1=2; return 0;}'               = "expected a variable on the left"
    'int main(){int a=1; a+2=3; return a;}'    = "expected a variable on the left"
    'int main(){int a=1; (a*2)=3; return a;}'  = "expected a variable on the left"
    'int main(){int a=1; -a=3; return a;}'     = "expected a variable on the left"
    'int main(){int a=1; +a=3; return a;}'     = "expected a variable on the left"
    'int main(){int a=1; (a=2)=3; return a;}'  = "expected a variable on the left"
}

$output = .\koacc.exe missing.cc 2>&1
if ($LASTEXITCODE -ne 1 -or "$output" -notlike '*error: cannot open*') {
    throw "Expected a file error, got: $output"
}
foreach ($entry in $invalid.GetEnumerator()) {
    Set-Content input.cc -Value $entry.Key -Encoding ascii -NoNewline
    $output = .\koacc.exe input.cc 2>&1
    if ($LASTEXITCODE -ne 1 -or "$output" -notlike "*error: $($entry.Value)*") {
        throw "Expected '$($entry.Value)' for '$($entry.Key)', got: $output"
    }
}
Write-Host "Passed $($invalid.Count + 1) diagnostic tests."

$ErrorActionPreference = 'Stop'
$declarations = @('#include <stdio.h>')
$checks = @('int main() {')
$assembly = for ($i = 0; $i -lt $bodies.Count; ++$i) {
    $body = $bodies[$i]
    Set-Content input.cc -Value "int main() { $body }" -Encoding utf8
    $code = .\koacc.exe input.cc
    if ($LASTEXITCODE -ne 0) { throw "Failed to compile '$body'" }

    # 替换导出名，所有用例只需汇编和链接一次。
    $code -replace '\bmain\b', "calc$i"
    $declarations += 'extern "C" int calc' + $i + '();'
    $declarations += "int ref$i() { $body }"
    $label = $body -replace '[\r\n]+', ' '
    $checks += "    if (calc$i() != ref$i()) { puts(`"FAIL: $label`"); return 1; }"
}
$checks += "    puts(`"Passed $($bodies.Count) differential tests.`");"
$checks += '}'
$assembly | Set-Content -Encoding ascii check.s
$declarations + $checks | Set-Content -Encoding ascii check.cc
