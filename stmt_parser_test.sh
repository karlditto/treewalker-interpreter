#!/usr/bin/env bash

# this script is for testing statement parsing

PASS=0
FAIL=0
RED=$'\e[38;5;196m'
GREEN=$'\e[38;5;46m'
RESET=$'\e[0m'
prefix="$(dirname $0)"

testcase() {
  local res="$("$prefix"/ditto --stmt-parser "$1")"
  if [[ "$res" = $2 ]]; then
    return 0
  else
    return 1
  fi
}

# local statement
txt='local a=1;'
read -r -d '' target <<-EOF
##LOCAL STMT
| |=
|  |a
|  |1
EOF
testcase "$txt" "$target"
if [[ $? -eq 0 ]]; then
  ((PASS += 1))
else
  echo test "$txt" failed
  echo AST output: "$("$prefix"/ditto --stmt-parser "$txt")"
  diff <(echo "$("$prefix"/ditto --stmt-parser "$txt")") <(echo "$target")
  ((FAIL += 1))
fi

# print statement
txt='print a;'
read -r -d '' target <<-EOF
##PRINT STMT
| |a
EOF
testcase "$txt" "$target"
if [[ $? -eq 0 ]]; then
  ((PASS += 1))
else
  echo test "$txt" failed
  echo AST output: "$("$prefix"/ditto --stmt-parser "$txt")"
  diff <(echo "$("$prefix"/ditto --stmt-parser "$txt")") <(echo "$target")
  ((FAIL += 1))
fi

# expr statement
txt='a=1;'
read -r -d '' target <<-EOF
##EXPR STMT
| |=
|  |a
|  |1
EOF
testcase "$txt" "$target"
if [[ $? -eq 0 ]]; then
  ((PASS += 1))
else
  echo test "$txt" failed
  echo AST output: "$("$prefix"/ditto --stmt-parser "$txt")"
  diff <(echo "$("$prefix"/ditto --stmt-parser "$txt")") <(echo "$target")
  ((FAIL += 1))
fi

# empty block statement
txt='{}'
read -r -d '' target <<-EOF
##BLOCK STMT
EOF
testcase "$txt" "$target"
if [[ $? -eq 0 ]]; then
  ((PASS += 1))
else
  echo test "$txt" failed
  echo AST output: "$("$prefix"/ditto --stmt-parser "$txt")"
  diff <(echo "$("$prefix"/ditto --stmt-parser "$txt")") <(echo "$target")
  ((FAIL += 1))
fi

# block statement
txt='
a=1;
print a;
{
  local a=2;
  print a;
}
'
read -r -d '' target <<-EOF
##EXPR STMT
| |=
|  |a
|  |1
##PRINT STMT
| |a
##BLOCK STMT
# #LOCAL STMT
|  |=
|   |a
|   |2
# #PRINT STMT
|  |a
EOF
testcase "$txt" "$target"
if [[ $? -eq 0 ]]; then
  ((PASS += 1))
else
  echo test "$txt" failed
  echo AST output: "$("$prefix"/ditto --stmt-parser "$txt")"
  diff <(echo "$("$prefix"/ditto --stmt-parser "$txt")") <(echo "$target")
  ((FAIL += 1))
fi

#nested block statement
txt='
{
  {
    {
      a=1;
    }
  }
}
'
read -r -d '' target <<-EOF
##BLOCK STMT
# #BLOCK STMT
#  #BLOCK STMT
#   #EXPR STMT
|    |=
|     |a
|     |1
EOF
testcase "$txt" "$target"
if [[ $? -eq 0 ]]; then
  ((PASS += 1))
else
  echo test "$txt" failed
  echo AST output: "$("$prefix"/ditto --stmt-parser "$txt")"
  diff <(echo "$("$prefix"/ditto --stmt-parser "$txt")") <(echo "$target")
  ((FAIL += 1))
fi

#if statement
txt='
if a==1 {
  print 'a';
} else if (b==1) {
  print 'b';
} else {
  print 'z';
}
'
read -r -d '' target <<-EOF
##IF COND
| |==
|  |a
|  |1
# #IF STMT
#  #BLOCK STMT
#   #PRINT STMT
|    |a
# #ELSE STMT
#  #IF COND
|   |==
|    |b
|    |1
#   #IF STMT
#    #BLOCK STMT
#     #PRINT STMT
|      |b
#   #ELSE STMT
#    #BLOCK STMT
#     #PRINT STMT
|      |z
EOF
testcase "$txt" "$target"
if [[ $? -eq 0 ]]; then
  ((PASS += 1))
else
  echo test "$txt" failed
  echo AST output: "$("$prefix"/ditto --stmt-parser "$txt")"
  diff <(echo "$("$prefix"/ditto --stmt-parser "$txt")") <(echo "$target")
  ((FAIL += 1))
fi

#block statement inside if statement
txt='
if i==1 {
  {
  local i=1;
  }
}
'
read -r -d '' target <<-EOF
##IF COND
| |==
|  |i
|  |1
# #IF STMT
#  #BLOCK STMT
#   #BLOCK STMT
#    #LOCAL STMT
|     |=
|      |i
|      |1
EOF
testcase "$txt" "$target"
if [[ $? -eq 0 ]]; then
  ((PASS += 1))
else
  echo test "$txt" failed
  echo AST output: "$("$prefix"/ditto --stmt-parser "$txt")"
  diff <(echo "$("$prefix"/ditto --stmt-parser "$txt")") <(echo "$target")
  ((FAIL += 1))
fi

#if statement inside block statement
txt='
{
  if i {
    a;
  }
}
'
read -r -d '' target <<-EOF
##BLOCK STMT
# #IF COND
|  |i
#  #IF STMT
#   #BLOCK STMT
#    #EXPR STMT
|     |a
EOF
testcase "$txt" "$target"
if [[ $? -eq 0 ]]; then
  ((PASS += 1))
else
  echo test "$txt" failed
  echo AST output: "$("$prefix"/ditto --stmt-parser "$txt")"
  diff <(echo "$("$prefix"/ditto --stmt-parser "$txt")") <(echo "$target")
  ((FAIL += 1))
fi

#nested block with a statement immediately follows, claude find this bug, after that, my account got banned
txt='
{ {print 1;} print 2; }
'
read -r -d '' target <<-EOF
##BLOCK STMT
# #BLOCK STMT
#  #PRINT STMT
|   |1
# #PRINT STMT
|  |2 
EOF
testcase "$txt" "$target"
if [[ $? -eq 0 ]]; then
  ((PASS += 1))
else
  echo test "$txt" failed
  echo AST output: "$("$prefix"/ditto --stmt-parser "$txt")"
  diff <(echo "$("$prefix"/ditto --stmt-parser "$txt")") <(echo "$target")
  ((FAIL += 1))
fi

#test return statement
txt='
a=1;
return a;
'
read -r -d '' target <<-EOF
##EXPR STMT
| |=
|  |a
|  |1
##RETURN STMT
| |a
EOF
testcase "$txt" "$target"
if [[ $? -eq 0 ]]; then
  ((PASS += 1))
else
  echo test "$txt" failed
  echo AST output: "$("$prefix"/ditto --stmt-parser "$txt")"
  diff <(echo "$("$prefix"/ditto --stmt-parser "$txt")") <(echo "$target")
  ((FAIL += 1))
fi

#test func def and call
txt='
func sum(a,b){
  print a+b;
  return a+b;
}
sum(1,2);
'
read -r -d '' target <<-EOF
##FUNC NAME & ARG
| |FUNC CALL()
|  |sum
|  |,
|   |a
|   |b
# #FUNC BODY
#  #BLOCK STMT
#   #PRINT STMT
|    |+
|     |a
|     |b
#   #RETURN STMT
|    |+
|     |a
|     |b
##EXPR STMT
| |FUNC CALL()
|  |sum
|  |,
|   |1
|   |2
EOF
testcase "$txt" "$target"
if [[ $? -eq 0 ]]; then
  ((PASS += 1))
else
  echo test "$txt" failed
  echo AST output: "$("$prefix"/ditto --stmt-parser "$txt")"
  diff <(echo "$("$prefix"/ditto --stmt-parser "$txt")") <(echo "$target")
  ((FAIL += 1))
fi

#test func def and call
txt='
func sum(a,b){
  print a+b;
  return a+b;
}
c=sum(1,2);
print c;
'
read -r -d '' target <<-EOF
##FUNC NAME & ARG
| |FUNC CALL()
|  |sum
|  |,
|   |a
|   |b
# #FUNC BODY
#  #BLOCK STMT
#   #PRINT STMT
|    |+
|     |a
|     |b
#   #RETURN STMT
|    |+
|     |a
|     |b
##EXPR STMT
| |=
|  |c
|  |FUNC CALL()
|   |sum
|   |,
|    |1
|    |2
##PRINT STMT
| |c
EOF
testcase "$txt" "$target"
if [[ $? -eq 0 ]]; then
  ((PASS += 1))
else
  echo test "$txt" failed
  echo AST output: "$("$prefix"/ditto --stmt-parser "$txt")"
  diff <(echo "$("$prefix"/ditto --stmt-parser "$txt")") <(echo "$target")
  ((FAIL += 1))
fi

echo -e PASS:"$GREEN$PASS$RESET" FAIL:"$RED$FAIL$RESET"
