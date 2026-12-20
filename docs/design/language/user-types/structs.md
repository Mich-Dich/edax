# Structs

A `struct` is **plain data**: what its header shows is public. It may have methods, and its block in the `.ed` may add private fields and methods.

## Rules

| Rule | Check |
|---|---|
| No `public:`/`protected:`/`private:` sections. What the `.edh` declares is public; fields and methods only its `.ed` block declares are private to the module | Syntax |
| No inheritance, no `virtual`, cannot be a base | Syntax |
| May implement interfaces (see [Inheritance and Interfaces](inheritance-and-interfaces.md)) | Allowed |
| No destructor | Syntax. If it needs one, it's a `class` |
| Methods: normal, `mut`, `move`, `static`, `compile_time`, `compile_time run_time` | Allowed, no restriction |
| Nested types (see [Classes](classes.md)) | Allowed |
| Fields: `T name;` or `T name = <default>;` | No `mut` on fields (see [Variables](../basics/variables.md)) |

### Construction
Only with designated fields: `T{ .field = value, ... }`.

- Fields may be listed in **any order**. They are evaluated left to right as written.
- Fields left out take their default. Leaving out a field **without** a default is an error.
- Outside its module a struct's private fields always take their defaults (they can't be named in `T{ ... }`), so a private field without a default makes the struct constructible only inside its module.
- Positional construction `employee{"Ann", 30, 1.0}` is not allowed.

```edax
struct employee {
    std::string name;
    u32         age    = 0;
    f64         salary = 0.0;

    bool is_senior() {
        return age >= 30;
    }

    void give_raise(f64 percent) mut {
        salary *= 1.0 + percent / 100.0;
    }
}

mut employee e = employee{ .name = std::string::from("Ann"), .age = 41 };
e.give_raise(5.0);              // OK: e is mut and give_raise is mut
bool s = e.is_senior();         // OK: a normal runtime method

employee f = employee{ .age = 3 };            // ERROR: .name has no default
employee g = employee{ std::string::from("x"), 1, 2.0 };  // ERROR: positional
```

### Copying and comparing
- A struct is a **copy type** if all its fields are copy types (see [Ownership, Copies, Moves and References](../memory/ownership-and-references.md)). Otherwise it is moved or cloned.
- `clone()` is provided automatically if every field can be cloned.
- `==` is **opt-in**: `bool operator==(employee& other) = default;` compares field by field.

### Header / source
A struct used by other modules declares its public fields and method declarations in the `.edh`. Its method bodies go in a `struct` block in the `.ed`, which may also add **private** fields and methods: state and helpers the struct's users don't see and can't reach (see [Headers, Sources and Modules](../organization/modules.md)). A struct without methods only needs the header.

```edax
// counter.edh
struct counter {
    u32 total = 0;
    void add(u32 n) mut;
}

// counter.ed
struct counter {
    u32 calls = 0;                       // private: not in the header
    void add(u32 n) mut { total += n; bump(); }
    void bump() mut { calls += 1; }      // private
}
```

### Layout
A struct has C's layout: fields in declaration order, each aligned for its type. `@std::layout` raises the alignment, packs the struct or makes implicit padding an error; `std::padding<N>` writes padding out (see [Memory Layout](layout.md)).

## Rationale
- **What makes a struct plain:** no inheritance and no destructor. Methods don't change that, so they have no restrictions. A class follows the same privacy rule; it differs only by a destructor, inheritance and a `protected:` section (see [Classes](classes.md)).
- **Private members in the `.ed`, as for classes:** a header shows only what a user may touch, for every type. Hidden state doesn't make a type own a resource; a destructor does, and that still needs a `class`.
- **Designated-only construction:** `employee{"Ann", 30, 1.0}` breaks silently when fields are reordered. Names are explicit and survive reordering.
- **No destructor on structs:** a type that runs code on destruction owns a resource, and that is the job of a `class`.
