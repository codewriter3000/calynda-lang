import {
  BUILTIN_CALL_DOCS,
  BUILTIN_TYPES,
  CANONICAL_TYPES,
  DECLARATION_DOCS,
  KEYWORD_DOCS,
  KEYWORDS,
  MEMORY_OPERATIONS,
  NUMERIC_LITERAL_NOTES,
  PARAMETER_FORMS,
  TYPE_ALIASES,
} from '../knowledge/keywords';
import { SURFACE } from '../knowledge/generated/surface';

export function getKeywordsResource(): string {
  const lines: string[] = [
    `# Calynda Keywords and Reserved Words (${SURFACE.version})\n`,
    '## Keywords',
    KEYWORDS.join(', '),
    '',
    '## Primitive Types',
    CANONICAL_TYPES.join(', '),
    '',
    '## Type Aliases',
    Object.entries(TYPE_ALIASES).map(([alias, type]) => `${alias} = ${type}`).join(', '),
    '',
    '## Memory Operations',
    'Reserved only where they are called, and allowed only inside `manual { ... }`:',
    MEMORY_OPERATIONS.join(', '),
    '',
    '## Predeclared Type Names',
    'Ordinary identifiers that the compiler declares for you:',
    BUILTIN_TYPES.join(', '),
    '',
    '## What Each Word Means',
  ];

  for (const [keyword, description] of Object.entries(KEYWORD_DOCS)) {
    lines.push(`- \`${keyword}\`: ${description}`);
  }

  lines.push('', '## Built-in Calls');
  for (const description of Object.values(BUILTIN_CALL_DOCS)) {
    lines.push(`- ${description}`);
  }

  lines.push('', '## Parameter Forms');
  for (const form of PARAMETER_FORMS) {
    lines.push(`- \`${form.syntax}\`: ${form.description}`);
  }

  lines.push('', '## Declaration Syntax');
  for (const decl of DECLARATION_DOCS) {
    lines.push(`- **${decl.name}**: \`${decl.syntax}\`: ${decl.description}`);
  }

  lines.push('', '## Numeric Literals');
  for (const note of NUMERIC_LITERAL_NOTES) lines.push(`- ${note}`);
  return lines.join('\n');
}
