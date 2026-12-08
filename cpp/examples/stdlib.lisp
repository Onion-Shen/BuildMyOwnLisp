; lispy 标准库示例（由测试 test_load.cpp 与 demo.lisp 使用）
;
; 语法提示：lambda 的函数体是一个 Q-表达式（{...}），
; 其中只能包含一个表达式。

; 阶乘：n! = n * (n-1)!
(def {fact} (\ {n}
  {if (== n 0)
     {1}
     {* n (fact (- n 1))}}))

; 斐波那契
(def {fib} (\ {n}
  {if (<= n 1)
     {n}
     {+ (fib (- n 1)) (fib (- n 2))}}))

; 生成 [a, b] 区间内的整数列表，要求 a <= b，例如 (range 1 5) => {1 2 3 4 5}
; 注意两点：
;   1. {a} 是包含符号 a 的字面数据；要取变量 a 的值要用 (list a)；
;   2. if 的空分支 {} 求值后是空 S-表达式 ()，不是 Q-表达式 {}，
;      所以基线情况用 {(list a)} 而不是 {}。
(def {range} (\ {a b}
  {if (>= a b)
     {(list a)}
     {join (list a) (range (+ a 1) b)}}))
