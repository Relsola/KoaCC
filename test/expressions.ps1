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

    # 无初始化器、表达式和带等号的列表。
    'int a; int *p; p=&a; *p=42; return a;'
    'int a={}; int b={42,}; return a+b;'
    'int a=7; int b={a*6}; return b;'
    'int a=7; int *p={&a}; *p+=35; return a;'
    'int a=42; int *p={}; int **q={&p}; *q=&a; return *p;'
    'int a=42; int *p={nullptr}; int **q={&p}; *q=&a; return **q;'
    'int a[3]; int b=0; a[2]=42; int *p={&a[2]}; return *p+b;'
    'int a[4097]; a[0]=2; a[4096]=40; return a[0]+a[4096];'
    'int a[2]; int n=&a[1]-a; return n;'

    # 取地址、间接读写和指针别名。
    'int a=5; int *p=&a; *p=*p+7; return a;'
    'int a=6; int *p=&a; int **q=&p; **q=**q*7; return *p;'
    'int a=1; int b=5; int *p=&a; int **q=&p; *q=&b; **q=9; return a*10+b;'
    'int a=3; int *p=0; int *q=nullptr; p=q=&a; *q=42; return *p;'
    'int a=4; int *p=&a; int *q=&*p; return *q;'
    'int a=3; int *p=&a; int *q=p; *q=*p*7; return a+*p;'
    'int a=1; int *p=&a; int *q=&*p; *q=42; return a;'
    'int a=2; int b=3; int *p=&a; int *q=p; p=&b; *q=8; return a*10+*p;'
    'int a=2; int b=3; int *p=&a; int **q=&p; *q=&b; **q=5; return *p;'
    'int a=1; int b=2; int *p=&a; *p=*(p=&b)+5; return a*10+b;'
    'int a=1; int *p=&a; int b=(*p=8)+1; return a*b;'
    'int a=1; int *p=&a; int **q=&p; int ***r=&q; ***r=42; return a;'

    # 单个对象按长度为 1 的数组做指针运算。允许形成尾后指针，不解引用它。
    'int a=40; int *p=&a; int *q=p+1; q[-1]+=1; *p+=q-p; return a;'
    'int a=42; int *p=1+&a; int n=-1; return *(n+p);'
    'int a=3; int *p=&a; int *q=p+1; return p-q;'
    'int a=42; int *p=&a; int *q=p+1; return *(q+(p-q));'
    'int a=1; int *p=&a; return ((p-(p+1))*5+1)/2;'
    'int a=42; int *p=&a; p+=1; p-=1; return p[0];'
    'int a=2; int *p=&a+1; int *q=&p[-1]; *q+=5; return a;'
    'int a=42; int *p=&a; int **q=&p; ++q; return **(q-1);'
    'int a=7; int *p=&a; int b=*p++; return b+*--p;'
    'int a=7; int *p=&a+1; int *q=p--; return (q-p)*10+*p;'
    'int a=5; int *p=&a; int b=(*p)++; ++*p; return b*10+a;'
    'int a=3; int *p=&a; int **q=&p; *q+=1; *q-=1; **q-=2; return a;'
    'int a=1; int *p=&a; p[0]=3; p[0]+=4; return a;'
    'int a=2; int *p=&a; *p++ += 5; return (p-&a)*10+a;'
    'int a=5; int *p=&a; int b=0; *p=b=9; return a+b;'
    'int a=3; int *p=&a; int **q=&p; q[0][0]=13; return a;'
    'int a=42; int *p=&a; int *q=p+1; return ((q-p)+2147483647)/2;'

    # 数组长度、初始化顺序、补零和相邻栈槽。
    'int a[3]; a[0]=6; a[2]=7; return a[0]*a[2];'
    'int a[4]={6,7}; return a[0]*a[1]+a[2]+a[3];'
    'int a[3]={}; return a[0]+a[1]+a[2];'
    'int a[]={10,20,12,}; return a[0]+a[1]+a[2];'
    'int a[]={42}; return *a;'
    'int i=1; int a[3]={i++,i++,i++}; return a[0]*100+a[1]*10+a[2]+i;'
    'int x=5; int a[3]={x,-2,x*3}; int b[2]={a[1],a[2]}; int y=1; b[1]++; return x+a[0]+b[0]+b[1]+y;'
    'int a[4097]={1}; a[4096]=41; return a[0]+a[2048]+a[4096];'

    # 数组退化、元素取址、指针数组和下标表达式的求值次数。
    'int a[3]={6,7}; int *p=a; int *q=&a[2]; *q=p[0]*p[1]; return *(a+2);'
    'int a[]={4,6,7}; int *p=a+3; return p[-1]*p[-2]+(p-a);'
    'int a[]={3,5,7}; int *p=&a[1]; *p++ += 4; return *p + a[1];'
    'int a[]={1,2}; int i=0; a[i++]+=5; return i*10+a[0];'
    'int a[]={1,2}; int i=0; a[i]=(i=1); return a[0]*10+a[1];'
    'int a[]={6,7}; int *p[]={a,&a[1]}; int **q=p; return **q * *q[1];'
    'int x=42; int *a[3]={nullptr,0}; int **p=&a[2]; *p=&x; return *a[2];'
    'int a[]={2,3}; int b[]={4,5}; int *p[2]={a,b}; p[1][0]+=p[0][1]; return b[0];'
)
# 加法和指针差的步长错误可能相互抵消，分别检查两种指针的寻址指令。
$strides = [ordered]@{
    'int a=42; int *p=&a; return *(p+1-1);' = 4
    'int a=0; int *p=&a; int **q=&p; return (q+1)-q;' = 8
}
$bodies += $strides.Keys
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
    'int main(){return 1--2;}'             = "expected ';'"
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
    'int main(){int a(42); return 0;}'         = "expected '='"
    'int main(){int a{}; return 0;}'           = "expected '='"
    'int main(){int a{42}; return 0;}'         = "expected '='"
    'int main(){int *p{nullptr}; return 0;}'   = "expected '='"
    'int main(){int a[3]{}; return 0;}'        = "expected '='"
    'int main(){int a[]{42}; return 0;}'       = "expected '='"
    'int main(){int a={1,2}; return 0;}'       = 'too many initializers'
    'int main(){int *p={1}; return 0;}'        = 'incompatible types'
    'int main(){int a={nullptr}; return 0;}'   = 'incompatible types'
    'int main(){int a[2]; int n={a+1-a}; return 0;}' = 'narrowing list initializer'
    'int main(){int a=; return 0;}'            = 'expected an integer'
    'int main(){int a=1 return a;}'            = "expected ';'"
    'int main(){x=2; return 0;}'               = 'undeclared variable'
    'int main(){int a=1; a=b=2; return a;}'    = 'undeclared variable'
    'int main(){int a=1; a=; return a;}'       = 'expected an integer'
    'int main(){int a=1; a=2 return a;}'       = "expected ';'"
    'int main(){1=2; return 0;}'               = "expected a modifiable lvalue"
    'int main(){int a=1; a+2=3; return a;}'    = "expected a modifiable lvalue"
    'int main(){int a=1; (a*2)=3; return a;}'  = "expected a modifiable lvalue"
    'int main(){int a=1; -a=3; return a;}'     = "expected a modifiable lvalue"
    'int main(){int a=1; +a=3; return a;}'     = "expected a modifiable lvalue"
    'int main(){int a=1; (a=2)=3; return a;}'  = "expected a modifiable lvalue"
    'int main(){int *p=3; return 0;}'         = 'incompatible types'
    'int main(){int a=0; int *p=a; return 0;}' = 'incompatible types'
    'int main(){int a=1; int b=&a; return b;}' = 'incompatible types'
    'int main(){int a=1; return &a;}'          = 'incompatible types'
    'int main(){int a=1; int **p=&a; return 0;}' = 'incompatible types'
    'int main(){int *p=nullptr; p=&p; return 0;}' = 'incompatible types'
    'int main(){int a=1; int &r=a; return r;}' = 'references are not supported'
    'int main(){int a=1; int &r={a}; return r;}' = 'references are not supported'
    'int main(){int *p=nullptr; int *&r=p; return 0;}' = 'references are not supported'
    'int main(){int &&r=1; return r;}' = "unsupported operator '&&'"
    'int main(){int a=1; return *a;}'           = 'dereference requires a pointer'
    'int main(){int *p=&1; return 0;}'          = 'expected an lvalue'
    'int main(){int a=0; int *p=&a; return p+p;}' = 'invalid pointer arithmetic'
    'int main(){int a=0; int *p=&a; return 1-p;}' = 'invalid pointer arithmetic'
    'int main(){int a=0; int *p=&a; return p*2;}' = 'invalid pointer arithmetic'
    'int main(){int a=0; int *p=&a; return p-&p;}' = 'invalid pointer arithmetic'
    'int main(){int a=0; int *p=&a; p-=p; return 0;}' = 'compound assignment requires an integer'
    'int main(){int a=0; return a[0];}'        = 'subscript requires a pointer'
    'int main(){return nullptr+1;}'             = 'invalid nullptr arithmetic'
    'int main(){int a=1; int *p=&a; *p=p; return 0;}' = 'incompatible types'
    'int main(){int a=1; int *p=&a; (p+1)++; return 0;}' = 'expected an lvalue'
    'int main(){int a=1; int *p=&a; return *p/(&a);}' = 'invalid pointer arithmetic'
    'int main(){int a[0]={}; return 0;}' = 'expected a positive array bound'
    'int main(){int a[-1]; return 0;}' = 'expected a positive array bound'
    'int main(){int n=2; int a[n]; return 0;}' = 'expected a positive array bound'
    'int main(){int a[]={}; return 0;}' = 'cannot infer array bound'
    'int main(){int a[]; return 0;}' = 'expected an array bound or initializer'
    'int main(){int a[1]={1,2}; return 0;}' = 'too many array initializers'
    'int main(){int a[2]={1 2}; return 0;}' = "expected '}'"
    'int main(){int a[2]=1; return 0;}' = "expected '{'"
    'int main(){int a[1]={a[0]}; return 0;}' = 'variable used in its own initializer'
    'int main(){int a[1]={nullptr}; return 0;}' = 'incompatible types'
    'int main(){int *a[]={1}; return 0;}' = 'incompatible types'
    'int main(){int a[2]; a=1; return 0;}' = 'cannot use the whole array'
    'int main(){int a[2]; a++; return 0;}' = 'cannot use the whole array'
    'int main(){int a[2]; a+=1; return 0;}' = 'cannot use the whole array'
    'int main(){int a[2]; int *p=&a; return 0;}' = 'cannot use the whole array'
    'int main(){int a[2]; int b[]={a+1-a}; return 0;}' = 'narrowing list initializer'
    'int main(){int *a[2147483647]; return 0;}' = 'local stack frame too large'
    'int main(){int a[536870910]; int b=0; return 0;}' = 'local stack frame too large'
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
# 单独捕获标准错误，避免 PowerShell 给诊断加上自己的错误格式。
function Assert-SourceDiagnostic($source, $header, $line, $marker) {
    [IO.File]::WriteAllText((Join-Path $PWD 'input.cc'), $source, [Text.UTF8Encoding]::new($true))
    cmd.exe /d /c '.\koacc.exe input.cc 1>diagnostic.s 2>diagnostic.txt'
    $status = $LASTEXITCODE
    $actual = [IO.File]::ReadAllText((Join-Path $PWD 'diagnostic.txt')).Replace("`r`n", "`n")
    $expected = "input.cc:${header}`n$line`n$marker`n"
    if ($status -ne 1 -or $actual -cne $expected -or (Select-String -Path diagnostic.s -SimpleMatch 'error:')) {
        throw "Unexpected diagnostic for '$source':`n$actual`nExpected:`n$expected"
    }
}

Assert-SourceDiagnostic '' "1:1: error: expected 'int'" ' 1 | ' '   | ^'
Assert-SourceDiagnostic "int main(){return 0;`n" "2:1: error: expected '}' at end of file" ' 2 | ' '   | ^'
Assert-SourceDiagnostic "int main(){`r`n    int a = 1  // comment`r`n    return a;`r`n}" `
    "2:14: error: expected ';' after statement" ' 2 |     int a = 1  // comment' '   |              ^'
Assert-SourceDiagnostic "int main(){`n    int a = nullptr;`n    return a;`n}" `
    "2:13: error: incompatible types: expected 'int', got 'nullptr'" ' 2 |     int a = nullptr;' '   |             ^~~~~~~'
Assert-SourceDiagnostic (("`n" * 9) + 'int main(){return 2147483648;}') `
    '10:19: error: integer out of range' ' 10 | int main(){return 2147483648;}' '    |                   ^~~~~~~~~~'
$comment = [string][char]0x4E2D + [char]0x6587
Assert-SourceDiagnostic "int main(){`n`treturn /* $comment */ x;`n}" `
    "2:22: error: undeclared variable 'x'" " 2 | `treturn /* $comment */ x;" "   | `t                  ^"
Write-Host 'Passed source diagnostic formatting tests.'

# 不读取未初始化的变量，直接检查栈槽和数组元素是否写零。
foreach ($suffix in '', ' = {}') {
    Set-Content input.cc -Encoding ascii -Value "int main(){ int a$suffix; int *p$suffix; int b[3]$suffix; int *q[2]$suffix; return 0; }"
    $code = .\koacc.exe input.cc
    if ($LASTEXITCODE -ne 0) { throw "Failed to compile declarations with '$suffix'" }
    $zeros = @($code -match '^    push 0$|^    mov (DWORD|QWORD) PTR \[rdx\], 0$')
    if ($suffix -eq '' -and $zeros.Count -ne 0) {
        throw 'Unexpected zero initialization without an initializer'
    }
    if ($suffix -ne '' -and ($zeros -join ',') -ne '    push 0,    push 0,    mov DWORD PTR [rdx], 0,    mov QWORD PTR [rdx], 0') {
        throw "Unexpected empty list initialization: $zeros"
    }
}

$declarations = @('#include <stdio.h> // puts')
$checks = @('int main() {')
$assembly = for ($i = 0; $i -lt $bodies.Count; ++$i) {
    $body = $bodies[$i]
    Set-Content input.cc -Value "int main() { $body }" -Encoding utf8
    $code = .\koacc.exe input.cc
    if ($LASTEXITCODE -ne 0) { throw "Failed to compile '$body'" }
    $stride = $strides[$body]
    if ($stride -and $code -notcontains "    lea rax, [rax + rcx * $stride]") {
        throw "Expected stride $stride for '$body'"
    }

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
