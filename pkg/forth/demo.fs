\ demo.fs - a few things Forth can do.   forth demo.fs
: sq ( n -- n*n ) dup * ;
: fact ( n -- n! ) dup 2 < if drop 1 else dup 1- recurse * then ;
: stars ( n -- ) 0 ?do 42 emit loop ;
: triangle ( n -- ) 1+ 1 ?do cr i stars loop ;
: fib ( n -- f ) 0 1 rot 0 ?do over + swap loop drop ;
: const create , does> @ ;
42 const answer
: squares 11 1 do i sq . loop ;
." squares: " squares cr
." 10! = " 10 fact . cr
." fib 20 = " 20 fib . cr
." answer = " answer . cr
5 triangle cr
