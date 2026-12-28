import { checkSource, CompilerSymbol } from '../compiler';
import { DiagnosticReport, fromCompilerDiagnostic } from '../analyzer/diagnostics';

export interface AnalyzeInput {
  code: string;
  target?: string;
}

export interface AnalyzeResult {
  /** Top-level declarations by name, with the type the compiler gave each. */
  symbols: Record<string, string>;
  /** The same declarations with kind, position and flags. */
  declarations: CompilerSymbol[];
  diagnostics: string[];
  diagnosticDetails: DiagnosticReport[];
  parseErrors: string[];
  parseErrorDetails: DiagnosticReport[];
}

function describe(symbol: CompilerSymbol): string {
  if (symbol.returns !== undefined) {
    return `(${(symbol.parameters ?? []).join(', ')}) -> ${symbol.returns}`;
  }
  return symbol.type ?? symbol.kind;
}

export function analyzeCode(input: AnalyzeInput): AnalyzeResult {
  const checked = checkSource(input.code, { target: input.target, advisories: true });
  const reports = checked.diagnostics.map(fromCompilerDiagnostic);
  const parseErrorDetails = reports.filter(r => r.stage === 'parse');
  const diagnosticDetails = reports.filter(r => r.stage !== 'parse');
  const symbols: Record<string, string> = {};

  for (const symbol of checked.symbols) {
    symbols[symbol.name] = describe(symbol);
  }

  return {
    symbols,
    declarations: checked.symbols,
    diagnostics: diagnosticDetails.map(d => d.formatted),
    diagnosticDetails,
    parseErrors: parseErrorDetails.map(d => d.formatted),
    parseErrorDetails,
  };
}
