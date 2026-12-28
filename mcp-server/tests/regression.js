const assert = require('node:assert/strict');
const { spawnSync } = require('node:child_process');

const { buildDiagnosticReport } = require('../dist/analyzer/diagnostics.js');
const { findCompiler, checkSource } = require('../dist/compiler.js');
const { handleToolCall } = require('../dist/index.js');
const { EXAMPLES } = require('../dist/knowledge/examples.js');
const { SURFACE } = require('../dist/knowledge/generated/surface.js');
const { KEYWORDS, PRIMITIVE_TYPES } = require('../dist/knowledge/keywords.js');

function parseToolText(result) {
  assert.ok(result);
  assert.ok(Array.isArray(result.content));
  assert.equal(result.content[0].type, 'text');
  return JSON.parse(result.content[0].text);
}

async function run() {
  // This server has no parser of its own: everything below is the compiler's answer.
  const compiler = findCompiler();
  const probe = spawnSync(compiler, ['surface'], { encoding: 'utf8' });
  assert.ok(!probe.error && probe.status === 0,
    `these tests need the Calynda compiler (tried ${compiler}); build it with \`make -C ../compiler calynda\` or set CALYNDA_BIN`);

  // The generated knowledge is the compiler's, not a copy that has drifted.
  assert.deepEqual(JSON.parse(probe.stdout), JSON.parse(JSON.stringify(SURFACE)),
    'src/knowledge/generated/surface.ts is out of date; run `npm run sync`');
  assert.ok(KEYWORDS.includes('thread_local') && PRIMITIVE_TYPES.includes('float64'));

  const code = 'start(string[] args) -> missingSymbol;\n';

  const analyzeResult = parseToolText(
    await handleToolCall('analyze_calynda_code', { code })
  );
  assert.ok('symbols' in analyzeResult, 'analyze route should expose symbols');
  assert.ok('declarations' in analyzeResult, 'analyze route should expose declarations');
  assert.ok('diagnosticDetails' in analyzeResult, 'analyze route should expose structured diagnostics');
  assert.ok(!('valid' in analyzeResult), 'analyze route must not return validator-shaped output');
  assert.match(analyzeResult.diagnostics[0], /Unresolved identifier 'missingSymbol'/);
  assert.equal(analyzeResult.diagnosticDetails[0].line, 1);
  assert.equal(analyzeResult.diagnosticDetails[0].column, 25);

  const validateResult = parseToolText(
    await handleToolCall('validate_calynda_types', { code })
  );
  assert.equal(validateResult.valid, false, 'an unresolved name is not valid');
  assert.ok(Array.isArray(validateResult.warningDetails), 'validate route should expose structured warning details');
  assert.ok(!('symbols' in validateResult), 'validate route must not return analyzer-shaped output');

  // Type errors are found, which the old built-in checker could not do.
  const typeError = parseToolText(await handleToolCall('validate_calynda_types', {
    code: 'start -> {\n    int32 x = "text";\n    return 0;\n};\n',
  }));
  assert.equal(typeError.valid, false);
  assert.match(typeError.errors[0], /Cannot assign expression of type string/);

  // Declarations come back with the compiler's types.
  const analyzed = parseToolText(await handleToolCall('analyze_calynda_code', {
    code: 'export int32 add = (int32 a, int32 b) -> a + b;\nfloat64 ratio = 0.5;\nstart -> add(1, 2);\n',
  }));
  assert.equal(analyzed.symbols.add, '(a, b) -> int32');
  assert.equal(analyzed.symbols.ratio, 'float64');
  assert.deepEqual(analyzed.parseErrors, []);

  // A syntax error is reported as a parse error with its position.
  const parseError = parseToolText(await handleToolCall('analyze_calynda_code', {
    code: 'start -> { return 0 }\n',
  }));
  assert.match(parseError.parseErrors[0], /1:21: Expected ';' after return statement/);

  // Warnings do not make a program invalid, and link to the catalog.
  const raced = parseToolText(await handleToolCall('validate_calynda_types', {
    code: 'start -> {\n    int32 shared = 0;\n    Thread t = spawn () -> { shared = 1; exit; };\n    t.join();\n    return 0;\n};\n',
  }));
  assert.equal(raced.valid, true);
  assert.match(raced.warnings[0], /Possible data race/);

  const report = buildDiagnosticReport({
    severity: 'warning',
    message: 'Dynamic callable dispatch through runtime helper dispatch.',
    line: 1,
    column: 1,
  });
  assert.ok(report.catalogMatches.length > 0, 'known diagnostics should attach catalog matches');
  assert.equal(report.catalogMatches[0].key, 'external-call-dispatch');

  // Every example this server hands out is a program the compiler accepts.
  let compiled = 0;
  for (const example of EXAMPLES) {
    if ((example.language ?? 'cal') !== 'cal') continue;
    const checked = checkSource(example.code);
    const errors = checked.diagnostics
      .filter(d => d.severity === 'error')
      .map(d => `${d.line}:${d.column} ${d.message}`);
    assert.ok(checked.ok, `example '${example.name}' does not compile: ${errors.join('; ')}`);
    compiled++;
  }
  assert.ok(compiled >= 30, 'the example corpus should not shrink unnoticed');

  // The grammar resource is the compiler's file, byte for byte.
  const grammar = require('node:fs').readFileSync(
    require('node:path').join(__dirname, '..', '..', 'compiler', 'calynda.ebnf'), 'utf8');
  assert.equal(require('../dist/knowledge/grammar.js').CALYNDA_GRAMMAR, grammar,
    'src/knowledge/generated/grammar.ts is out of date; run `npm run sync`');

  console.log(`MCP regression tests passed (${compiled} examples compiled).`);
}

run().catch((err) => {
  console.error(err);
  process.exit(1);
});
