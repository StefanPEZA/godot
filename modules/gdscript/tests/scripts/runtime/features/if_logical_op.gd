# `if` conditions with `and`/`or` are compiled into direct jumps instead of a temporary boolean.
# Compare the branch taken against the value of the same expression evaluated outside of `if`.

const TRUE_CONST = true
const FALSE_CONST = false

var calls: Array[String] = []


func test():
	print("=== Two operands ===")
	check(2, "a and b", func(v):
		if v[0] and v[1]: return true
		return false,
		func(v): return v[0] and v[1])
	check(2, "a or b", func(v):
		if v[0] or v[1]: return true
		return false,
		func(v): return v[0] or v[1])

	print("=== Three operands ===")
	check(3, "a and b and c", func(v):
		if v[0] and v[1] and v[2]: return true
		return false,
		func(v): return v[0] and v[1] and v[2])
	check(3, "a or b or c", func(v):
		if v[0] or v[1] or v[2]: return true
		return false,
		func(v): return v[0] or v[1] or v[2])
	check(3, "a and b or c", func(v):
		if v[0] and v[1] or v[2]: return true
		return false,
		func(v): return v[0] and v[1] or v[2])
	check(3, "a or b and c", func(v):
		if v[0] or v[1] and v[2]: return true
		return false,
		func(v): return v[0] or v[1] and v[2])
	check(3, "a and (b or c)", func(v):
		if v[0] and (v[1] or v[2]): return true
		return false,
		func(v): return v[0] and (v[1] or v[2]))
	check(3, "(a or b) and c", func(v):
		if (v[0] or v[1]) and v[2]: return true
		return false,
		func(v): return (v[0] or v[1]) and v[2])

	print("=== Four operands ===")
	check(4, "(a and b) and (c and d)", func(v):
		if (v[0] and v[1]) and (v[2] and v[3]): return true
		return false,
		func(v): return (v[0] and v[1]) and (v[2] and v[3]))
	check(4, "(a and b) or (c and d)", func(v):
		if (v[0] and v[1]) or (v[2] and v[3]): return true
		return false,
		func(v): return (v[0] and v[1]) or (v[2] and v[3]))
	check(4, "(a or b) and (c or d)", func(v):
		if (v[0] or v[1]) and (v[2] or v[3]): return true
		return false,
		func(v): return (v[0] or v[1]) and (v[2] or v[3]))
	check(4, "(a or b) or (c or d)", func(v):
		if (v[0] or v[1]) or (v[2] or v[3]): return true
		return false,
		func(v): return (v[0] or v[1]) or (v[2] or v[3]))
	check(4, "a or (b and (c or d))", func(v):
		if v[0] or (v[1] and (v[2] or v[3])): return true
		return false,
		func(v): return v[0] or (v[1] and (v[2] or v[3])))
	check(4, "not a and b or not (c or d)", func(v):
		if not v[0] and v[1] or not (v[2] or v[3]): return true
		return false,
		func(v): return not v[0] and v[1] or not (v[2] or v[3]))

	print("=== Elif chain ===")
	elif_chain()

	print("=== Short-circuit ===")
	short_circuit()

	print("=== Non-boolean operands ===")
	non_boolean()

	print("=== Temporaries and constants ===")
	temporaries_and_constants()


# Runs both callables for every combination of `count` boolean inputs.
func check(count: int, label: String, with_if: Callable, with_expr: Callable):
	var fail := false
	for i in 1 << count:
		var v := []
		for bit in count:
			v.push_back(i & (1 << bit) != 0)
		if with_if.call(v) != with_expr.call(v):
			fail = true
			prints("  mismatch for", v)
	prints(label + ":", "FAIL" if fail else "SUCCESS")


func classify(a: bool, b: bool, c: bool) -> int:
	if a and b:
		return 1
	elif a or c:
		return 2
	elif b and not c:
		return 3
	else:
		return 4


func elif_chain():
	var fail := false
	for i in 8:
		var a := i & 1 != 0
		var b := i & 2 != 0
		var c := i & 4 != 0
		var expected := 1 if a and b else (2 if a or c else (3 if b and not c else 4))
		if classify(a, b, c) != expected:
			fail = true
	prints("if/elif/else:", "FAIL" if fail else "SUCCESS")


func value(p_name: String, p_value):
	calls.push_back(p_name)
	return p_value


func short_circuit():
	calls.clear()
	if value("a", false) and value("b", true):
		calls.push_back("then")
	else:
		calls.push_back("else")
	print(calls)

	calls.clear()
	if value("a", true) or value("b", false):
		calls.push_back("then")
	print(calls)

	calls.clear()
	if value("a", false) or value("b", true) and value("c", false) or value("d", true):
		calls.push_back("then")
	print(calls)

	calls.clear()
	if (value("a", true) or value("b", true)) and (value("c", false) or value("d", false)):
		calls.push_back("then")
	else:
		calls.push_back("else")
	print(calls)


func non_boolean():
	var values := [null, 0, 1, 0.0, -1.5, "", "x", [], [0], {}, Vector2.ZERO, Vector2.ONE, self, RefCounted.new()]
	var fail := false
	for x in values:
		for y in values:
			var taken_and := false
			if x and y:
				taken_and = true
			var taken_or := false
			if x or y:
				taken_or = true
			if taken_and != (x and y) or taken_or != (x or y):
				fail = true
				prints("  mismatch for", x, y)
	prints("variants:", "FAIL" if fail else "SUCCESS")


func get_items() -> Array:
	return [1, 2, 3]


func temporaries_and_constants():
	var node := Node.new()
	if get_items().size() > 2 and node.get_child_count() == 0 and get_items()[0] == 1:
		print("calls and member access: SUCCESS")
	else:
		print("calls and member access: FAIL")
	node.free()

	var x := true
	if TRUE_CONST and x:
		print("constant left operand: SUCCESS")
	else:
		print("constant left operand: FAIL")
	if FALSE_CONST or not x:
		print("constant left operand (or): FAIL")
	else:
		print("constant left operand (or): SUCCESS")
	if x and FALSE_CONST:
		print("constant right operand: FAIL")
	else:
		print("constant right operand: SUCCESS")
