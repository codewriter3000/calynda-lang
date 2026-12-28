import { SURFACE } from './generated/surface';

export interface TypeInfo {
  name: string;
  description: string;
  size?: string;
  range?: string;
  examples: string[];
}

const HAND_WRITTEN: Record<string, TypeInfo> = {
  int8: { name: 'int8', description: 'Signed 8-bit integer', range: '-128 to 127', examples: ['int8 x = 42;', 'int8 y = -100;'] },
  int16: { name: 'int16', description: 'Signed 16-bit integer', range: '-32768 to 32767', examples: ['int16 x = 1000;'] },
  int32: { name: 'int32', description: 'Signed 32-bit integer', range: '-2^31 to 2^31-1', examples: ['int32 count = 0;', 'int32 x = -500000;'] },
  int64: { name: 'int64', description: 'Signed 64-bit integer', range: '-2^63 to 2^63-1', examples: ['int64 bigNum = 9999999999;'] },
  uint8: { name: 'uint8', description: 'Unsigned 8-bit integer', range: '0 to 255', examples: ['uint8 byte = 255;'] },
  uint16: { name: 'uint16', description: 'Unsigned 16-bit integer', range: '0 to 65535', examples: ['uint16 port = 8080;'] },
  uint32: { name: 'uint32', description: 'Unsigned 32-bit integer', range: '0 to 2^32-1', examples: ['uint32 flags = 0xFF;'] },
  uint64: { name: 'uint64', description: 'Unsigned 64-bit integer', range: '0 to 2^64-1', examples: ['uint64 bigUnsigned = 18446744073709551615;'] },
  float32: { name: 'float32', description: 'IEEE 754 32-bit floating point. Arithmetic is rounded to single precision.', examples: ['float32 pi = 3.14;', 'float32 e = 2.718;'] },
  float64: { name: 'float64', description: 'IEEE 754 64-bit floating point', examples: ['float64 precise = 3.141592653589793;'] },
  num: { name: 'num', description: 'Any integer type. A function written against `num` accepts every integer width; floats are not accepted.', examples: ['num twice = (num value) -> value + value;'] },
  bool: { name: 'bool', description: 'Boolean true/false value', examples: ['bool flag = true;', 'bool done = false;'] },
  char: { name: 'char', description: 'A character. One byte when stored in a string or through a pointer.', examples: ["char letter = 'A';", "char newline = '\\n';"] },
  string: { name: 'string', description: 'Immutable text. `+` concatenates, `==` compares contents, `.length` is the byte count.', examples: ['string greeting = "hello";', 'string name = "world";'] },
  void: { name: 'void', description: 'No return value (functions implicitly return null)', examples: ['void doSomething = () -> { exit; };'] },
  mmio: { name: 'mmio<T>', description: 'Typed volatile memory-mapped I/O handle. Supports `.value` loads/stores, typed `offset`, and address-oriented cache helpers.', examples: ['manual { mmio<uint32> reg = 0x4000_0000; reg.value = 1; };', 'cacheclean(reg);'] },
  thread: { name: 'Thread', description: 'Opaque handle to a running thread. Created by spawning a zero-argument void callable. Supports .join() and .cancel(). Cancellation follows pthread cancellation semantics.', examples: ['Thread worker = spawn () -> { exit; };', 'worker.join();', 'worker.cancel();'] },
  future: { name: 'Future<T>', description: 'Opaque handle to a spawned zero-argument non-void callable. Supports .get() and .cancel().', examples: ['Future<int32> job = spawn () -> 42;', 'int32 value = job.get();', 'job.cancel();'] },
  mutex: { name: 'Mutex', description: 'Mutual exclusion lock. Created with Mutex.new(). Supports .lock() and .unlock().', examples: ['Mutex guard = Mutex.new();', 'guard.lock();', 'guard.unlock();'] },
  atomic: { name: 'Atomic<T>', description: 'An atomically updated cell holding one value. Construct with Atomic.new(value); supported operations are load, store, and exchange.', examples: ['Atomic<int32> cell = Atomic.new(0);', 'int32 current = cell.load();', 'cell.store(1);', 'int32 old = cell.exchange(2);'] },
};

/** Type documentation, with sizes taken from the compiler rather than written here. */
export const TYPE_DOCS: Record<string, TypeInfo> = (() => {
  const docs: Record<string, TypeInfo> = { ...HAND_WRITTEN };

  for (const type of SURFACE.types) {
    const doc = docs[type.name] ?? { name: type.name, description: `A ${type.kind} type.`, examples: [] };
    const aliases = SURFACE.typeAliases.filter(a => a.type === type.name).map(a => `\`${a.name}\``);

    docs[type.name] = {
      ...doc,
      size: type.name === 'string' ? undefined : `${type.bytes} byte${type.bytes === 1 ? '' : 's'}`,
      description: aliases.length > 0
        ? `${doc.description} Also spelled ${aliases.join(' or ')}.`
        : doc.description,
    };
  }
  return docs;
})();
