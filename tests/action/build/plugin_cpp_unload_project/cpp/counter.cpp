// A static member of a template: g++ gives it a "unique" symbol, which keeps a library that exports it loaded.
template <class T> struct counted { static int made; };
template <class T> int counted<T>::made = 40;
extern "C" int next_number() { return ++counted<int>::made; }
