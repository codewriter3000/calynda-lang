import { spawnSync } from 'node:child_process';
import { existsSync } from 'node:fs';
import * as path from 'node:path';

/**
 * The one way this server learns anything about a Calynda program: it asks
 * the compiler. `calynda check --json` runs the real parser, type checker
 * and code generator, so a program this server calls valid is one that
 * builds, and every message is the compiler's own.
 */

export interface CompilerDiagnostic {
  severity: 'error' | 'warning' | 'advisory' | 'note';
  stage?: string;
  message: string;
  line?: number;
  column?: number;
  endColumn?: number;
  related?: { line: number; column: number };
}

export interface CompilerSymbol {
  name: string;
  kind: string;
  type?: string;
  returns?: string;
  parameters?: string[];
  line: number;
  column: number;
  exported?: boolean;
  final?: boolean;
}

export interface CheckResult {
  file: string;
  ok: boolean;
  target: string;
  diagnostics: CompilerDiagnostic[];
  symbols: CompilerSymbol[];
}

export class CompilerUnavailableError extends Error {
  constructor(detail: string) {
    super(
      `The Calynda compiler could not be run (${detail}). ` +
      'Set the CALYNDA_BIN environment variable to the path of the `calynda` binary, ' +
      'put `calynda` on PATH, or build it with `make -C compiler calynda`.'
    );
    this.name = 'CompilerUnavailableError';
  }
}

/** The compiler to run: CALYNDA_BIN, a sibling source checkout, then PATH. */
export function findCompiler(): string {
  const fromEnv = process.env['CALYNDA_BIN'];
  if (fromEnv) return fromEnv;

  const sibling = path.resolve(__dirname, '..', '..', 'compiler', 'build', 'calynda');
  if (existsSync(sibling)) return sibling;

  return 'calynda';
}

export interface CheckOptions {
  /** x86_64 (default), aarch64 or riscv64. */
  target?: string;
  /** Also report minor performance advisories. */
  advisories?: boolean;
}

export function checkSource(code: string, options: CheckOptions = {}): CheckResult {
  const compiler = findCompiler();
  const args = ['check', '--json'];
  if (options.target) args.push('--target', options.target);
  if (options.advisories) args.push('--performance-advisories');
  args.push('-');

  const run = spawnSync(compiler, args, {
    input: code,
    encoding: 'utf8',
    maxBuffer: 16 * 1024 * 1024,
    timeout: 30_000,
  });

  if (run.error) {
    throw new CompilerUnavailableError(`${compiler}: ${run.error.message}`);
  }
  try {
    return JSON.parse(run.stdout) as CheckResult;
  } catch {
    const detail = (run.stderr || run.stdout || `exit status ${run.status}`).trim().split('\n')[0];
    throw new CompilerUnavailableError(
      `${compiler} did not answer \`check --json\`: ${detail}. It may be older than this server`
    );
  }
}
