## Usage with source file

./ditto -f fibonacci.ditto

## or just type expression

./ditto -i

## for more help

./ditto

## Expression Examples

### implicit declare

```
a=1
```

### ternary operator

```
a==1?"a==1":"a!=1"
```

## Statement Examples

### scoped block

```
a=1;{
  local a=2;
  print a;
}
print a;
```

### if statement

```
a=1;
if a==1 {
  print "a==1";
} else if (a==2) {
  print "a==2";
}
```

### while statement, this interpreter doesn't support for loop

```
str="hello";
a=1;
while (a/5!=1 and str!="hello world") {
  if (a==3) {
    str="hello world";
  }
  print a;
  a=a+1;
}
```
