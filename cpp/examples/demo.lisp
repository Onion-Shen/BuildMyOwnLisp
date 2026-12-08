; lispy 演示脚本
; 运行：./build/debug/cpp/lispy cpp/examples/demo.lisp

(def {fact} (\ {n} {if (== n 0) {1} {* n (fact (- n 1))}}))
(print "fact 5 =" (fact 5))

(def {add} (\ {x y} {+ x y}))
(def {add10} (add 10))              ; 部分应用：记住 x = 10
(print "add10 7 =" (add10 7))

(def {pack} (\ {x & xs} {xs}))      ; & 变参：xs 打包剩余实参
(print "pack 1 2 3 =" (pack 1 2 3))

(print "quote {1 2 3} =" {1 2 3})   ; Q-表达式不会被求值
(print "eval (list + 1 2) =" (eval (list + 1 2)))  ; 代码即数据

(print "demo ok")
