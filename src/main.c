//{{{ Includes

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <stdint.h>
#include <setjmp.h>
#include <errno.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>

typedef unsigned char* S; // ZERO-terminated byte arrays only
typedef int32_t Int;
typedef uint32_t Unt;
typedef int64_t Long;
typedef uint64_t Ulong;
typedef char Byte;
typedef bool Bool;
#define private static
#define Arr(T) T*
#define null NULL
#define NULLABLE
#define generic(...)
#define create(A, B) create_##A##B
#define ei else if
#define OUT
#define MIN(X, Y) (((X) < (Y)) ? (X) : (Y))
#define MAX(X, Y) (((X) > (Y)) ? (X) : (Y))
#define ZERO '\0'

jmp_buf excBuf;

#define print(...) \
  printf(__VA_ARGS__);\
  printf("\n");

//}}}
//{{{Utils
//{{{ Arena

#define CHUNK_QUANT 32768

typedef struct ArenaChunk ArenaChunk;

struct ArenaChunk { // :ArenaChunk
	size_t size;
	ArenaChunk* next;
	char memory[]; // flexible array member
};

typedef struct { // :Arena
	ArenaChunk* firstChunk;
	ArenaChunk* currChunk;
	int currInd;
} Arena;


private size_t
calculateChunkSize(size_t allocSize) { //:calculateChunkSize
// Calculates memory for a new chunk. Memory is quantized and is always 32 bytes less
// 32 for any possible padding malloc might use internally,
// so that the total allocation size is a good even number of OS memory pages
	size_t fullMemory = sizeof(ArenaChunk) + allocSize + 32;
	// struct header + main memory chunk + space for malloc bookkeep

	int mallocMemory = fullMemory < CHUNK_QUANT
						? CHUNK_QUANT
						: (fullMemory % CHUNK_QUANT > 0
							? (fullMemory/CHUNK_QUANT + 1)*CHUNK_QUANT
							: fullMemory);

	return mallocMemory - 32;
}

void*
allocateOnArena(size_t allocSize, Arena* a) { //:allocateOnArena
// Allocate memory in the arena, malloc'ing a new chunk if needed
	if ((size_t)a->currInd + allocSize >= a->currChunk->size) {
		if (a->currChunk->next != null && a->currChunk->next->size < allocSize) {
			// the next chunk is big enough, so we skip the rest of this chunk and move on
			print("reusing cleared memory from the arena!")
			a->currChunk = a->currChunk->next;
			a->currInd = 0;
		} else { // we need to allocate new chunk

			size_t newSize = calculateChunkSize(allocSize);
			ArenaChunk* newChunk = malloc(newSize);
			if (!newChunk) {
				perror("malloc error when allocating arena chunk");
				exit(EXIT_FAILURE);
			};
			// sizeof counts everything but the flexible array member, that's why we subtract it
			newChunk->size = newSize - sizeof(ArenaChunk);
			newChunk->next = a->currChunk->next; // if the arena has a (small) tail, don't lose it

			a->currChunk->next = newChunk;
			a->currChunk = newChunk;
			a->currInd = 0;
		}

	}
	void* result = (void*)(a->currChunk->memory + (a->currInd));
	a->currInd += allocSize;
	if (allocSize % 4 != 0)  {
		a->currInd += (4 - (allocSize % 4));
	}
	return result;
}

void
deleteArena(Arena* ar) { //:deleteArena
// Returns memory of the arena to the OS
	ArenaChunk* curr = ar->firstChunk;
	while (curr != null) {
		ArenaChunk* nextToFree = curr->next;
		free(curr);
		curr = nextToFree;
	}
	free(ar);
}

private void
clearArena(Arena* a) { //:clearArena
// Clears the memory of the arena for reuse. Does not free memory.
	a->currChunk = a->firstChunk;
	a->currInd = 0;
}

#define CHUNK_QUANT 32768

typedef struct ArenaChunk ArenaChunk;

struct ArenaChunk { // :ArenaChunk
	size_t size;
	ArenaChunk* next;
	char memory[]; // flexible array member
};

struct Arena { // :Arena
	ArenaChunk* firstChunk;
	ArenaChunk* currChunk;
	int currInd;
};


private size_t
minChunkSize(void) {
	return (size_t)(CHUNK_QUANT - 32);
}

Arena*
createArena() { //:createArena
	Arena* result = malloc(sizeof(Arena));

	size_t firstChunkSize = minChunkSize();
	ArenaChunk* firstChunk = malloc(firstChunkSize);
	if (!result || !firstChunk)
		{ longjmp(excBuf, 1); }

	firstChunk->size = firstChunkSize - sizeof(ArenaChunk);
	firstChunk->next = null;
	result->firstChunk = firstChunk;
	result->currChunk = firstChunk;
	result->currInd = 0;
	return result;
}

#define allocate(T, a) (T*)allocateOnArena(sizeof(T), a)
#define allocateArray(cap, T, a) (T*)allocateOnArena(cap*sizeof(T), a)
#define containerOf(ptr, Type, member) ((Type *)((char *)(ptr) - offsetof(Type, member)))

//}}}
//{{{ List

#define DEFINE_LIST_HEADER(T) \
	typedef struct {\
		T* c;\
		Int len;\
		Int cap;\
		Arena* arena;\
	} L##T;\
	private L ## T * createL ## T (Int initCapacity, Arena* a);\
	private T removeLast ## T (L##T * st);\
	private void add ## T (T newItem, L##T * st);

#define DEFINE_LIST(T)\
	private L##T * createL##T (int initCapacity, Arena* a) {\
		int capacity = initCapacity < 4 ? 4 : initCapacity;\
		L##T * result = allocate(L##T, a);\
		result->cap = capacity;\
		result->len = 0;\
		result->arena = a;\
		T* arr = allocateArray(capacity, T, a);\
		result->c = arr;\
		return result;\
	}\
	private T removeLast##T (L##T * st) {\
		st->len--;\
		return st->c[st->len];\
	}\
	private void add##T (T newItem, L##T * st) {\
		if (st->len < st->cap) {\
			memcpy((T*)(st->c) + (st->len), &newItem, sizeof(T));\
		} else {\
			T* newcent = allocateArray(2*(st->cap), T, st->arena);\
			memcpy(newcent, st->c, st->len*sizeof(T));\
			memcpy((T*)(newcent) + (st->len), &newItem, sizeof(T));\
			st->cap *= 2;\
			st->c = newcent;\
		}\
		st->len++;\
	}\

#define last(lst) lst->c[lst->len - 1]

DEFINE_LIST_HEADER(Int)
DEFINE_LIST_HEADER(Unt)
DEFINE_LIST_HEADER(Ulong)
DEFINE_LIST_HEADER(Byte);
DEFINE_LIST(Int);
DEFINE_LIST(Unt);
DEFINE_LIST(Ulong);
DEFINE_LIST(Byte);

//}}}
//{{{Text

typedef struct {
	char const* c;
	Int len;
} Text;

typedef struct {
	Arr(char) c;
	Int len;
	Int cap;
	Arena* a;
} StringBuilder;

private StringBuilder
createStringBuilder(Arena* a) {
	return (StringBuilder){.c = allocateArray(4, Byte, a), .len = 0, .cap = 4, .a = a};
}

private Bool
eq_Text_Text(Text a, Text b) {
	return a.len == b.len && memcmp(a.c, b.c, a.len) == 0;
}

private Text
text(char const* cString) {
	Int len = strlen(cString);
	return (Text){.c = cString, .len = len};
}

constexpr Text empty = {.c = null, .len = 0};

void
printString(Text s) {
	if (s.len == 0)
		{ return; }
	fwrite(s.c, 1, s.len, stdout);
	printf("\n");
}

void
printStringNoLn(Text s) {
	if (s.len == 0)
		{ return; }
	fwrite(s.c, 1, s.len, stdout);
}

private void
ensureCapacityStringBuilder(Int neededSpace, StringBuilder* sb) {
	if (neededSpace + sb->len < sb->cap)
		{ return; }
	Int newCap = MAX(sb->len + neededSpace, 2*sb->len);
	Arr(Byte) newContent = allocateArray(newCap, Byte, sb->a);
	memcpy(newContent, sb->c, sb->len);
	sb->cap = newCap;
	sb->c = newContent;
}

private void
appendStringBuilder(Text a, StringBuilder* sb) {
	ensureCapacityStringBuilder(a.len, sb);
	memcpy(sb->c + sb->len, a.c, a.len);
	sb->len += a.len;
}


private void
charAppendStringBuilder(char c, StringBuilder* sb) {
	ensureCapacityStringBuilder(1, sb);
	sb->c[sb->len] = c;
	sb->len++;
}

private void
printStringBuilder(StringBuilder s) {
	if (s.len == 0)
		{ return; }
	fwrite(s.c, 1, s.len, stdout);
	printf("\n");
}

private Text
freezeStringBuilder(StringBuilder* sb) {
	ensureCapacityStringBuilder(1, sb);
	sb->c[sb->len] = '\0';
	return (Text){.c = sb->c, .len = sb->len};
}

private Bool
containsChar(Text s, char c) {
	for (Int j = 0; j < s.len; j++) {
		if (s.c[j] == c)
		{ return true; }
	}
	return false;
}

__attribute__((error("Expression is not a constant"))) Text
notconst(void);
#define tConst(s) \
	__builtin_constant_p(s) ? ((Text){.c = (S)s, .len = sizeof(s) - 1}) : notconst()

private Text
concat(char const* s1, char const* s2, Arena* a) {
	Int len1 = strlen(s1);
	Int len2 = strlen(s2);
	Arr(char) concatenated = allocateOnArena(len1 + len2 + 1, a);
	memcpy(concatenated, s1, len1);
	memcpy(concatenated + len1, s2, len2);
	concatenated[len1 + len2] = '\0';
	return (Text){.c = concatenated, .len = len1 + len2};
}

private Text
concatDirAndSub(Text dir, char const* sub, Arena* a) {
	Int len2 = strlen(sub);
	Int totalLen = dir.len + len2 + 1;
	Arr(char) concatenated = allocateOnArena(totalLen + 1, a);
	memcpy(concatenated, dir.c, dir.len);
	concatenated[dir.len] = '/';
	memcpy(concatenated + dir.len + 1, sub, len2);
	concatenated[totalLen] = '\0';
	return (Text){.c = concatenated, .len = totalLen};
}

private Int
skipSpaces(Arr(char const) source, Int k, Int sentinel) {
	Int l = k;
	for (; l < sentinel; l++) {
		Byte currBt = source[l];
		if (currBt != ' ')
			{ return l; }
	}
	return l;
}

//Does haystack start with needle?
private Bool
startsWith(Text haystack, Text needle) {
	if (needle.len > haystack.len) {
		return false;
	} ei (needle.len == 0) {
		return true;
	}

	return memcmp(haystack.c, needle.c, needle.len) == 0;
}

private Text
copyStr(S s) {
	Int len = strlen(s);
	Text t = (Text){malloc(len + 1), len};
	memcpy(OUT t.c, s, len);
	return t;
}

#define eq(a, b) _Generic((a),\
	Text: _Generic((b),\
			Text: eq_Text_Text\
		)\
)(a, b)

//}}}

#define add(A, X) _Generic((X),\
	LInt*: addInt,\
	LUnt*: addUnt,\
	LUlong*: addUlong,\
	LCreateFile*: addCreateFile,\
	LVar*: addVar\
)(A, X)

//}}}
//{{{ Types

typedef enum {
	OP_ADD,
	OP_ADD_UNSIGNED,
	OP_MULTIPLY,
	OP_MULTIPLY_UNSIGNED,
	OP_MAX,
	OP_MIN,
	OP_AVG,
	OP_JOIN
} Operator;

typedef enum {
	RES_LONG,
	RES_ULONG,
	RES_DOUBLE,
	RES_STRING,
	RES_ERROR
} ResultType;

typedef struct {
	Text fixed; //The static error message
	Text dynamic; //The dynamically allocated part of error message
} ErrorMessage;

typedef struct {
	ResultType tp;
	Operator operator;
	Unt j0; //only for operator = OP_JOIN
	Unt j1; //only for operator = OP_JOIN
	union {
		Long longVal;
		Ulong ulongVal;
		double doubleVal;
		S stringVal; // no, just write to stdout
	} c;
	ErrorMessage em;
} Reduction;

typedef enum {
	whatToDoPrintVersion,
	whatToDoReduce
} WhatToDo;

typedef struct {
	WhatToDo whatToDo;
	int argc;
	Arr(S) argv;
	Reduction c;
} TaskDescription;

typedef Bool (*ReducerOfLine)(S, OUT Reduction*);

typedef struct {
	ResultType tp;
	union {
		Long longVal;
		Ulong ulongVal;
		double doubleVal;
	} c;
} NumberLexResult;

typedef struct {
	Arr(Byte) c;
	Unt len;
} Numeric;


//}}}
//{{{@@forward declarations
private size_t calculateChunkSize(size_t allocSize);
private void clearArena(Arena* a);
private size_t minChunkSize(void);
private StringBuilder createStringBuilder(Arena* a);
private Bool eq_Text_Text(Text a, Text b);
private Text text(char const* cString);
private void ensureCapacityStringBuilder(Int neededSpace, StringBuilder* sb);
private void appendStringBuilder(Text a, StringBuilder* sb);
private void charAppendStringBuilder(char c, StringBuilder* sb);
private void printStringBuilder(StringBuilder s);
private Text freezeStringBuilder(StringBuilder* sb);
private Bool containsChar(Text s, char c);
private Text concat(char const* s1, char const* s2, Arena* a);
private Text concatDirAndSub(Text dir, char const* sub, Arena* a);
private Int skipSpaces(Arr(char const) source, Int k, Int sentinel);
private Bool startsWith(Text haystack, Text needle);
private Text copyStr(S s);
private Bool isDigit(Byte a);
private void lexerError0(Reduction* r, S fixed, S dynamic);
private void pushInnumeric(Byte newByte, Numeric numeric);
private NumberLexResult decNumber(S s, Reduction* r, Bool isNegative);
private NumberLexResult hexNumber(S source, Reduction* r, Bool isNegative);
private Long calcIntegerWithinLimits(Numeric numeric);
private Bool integerWithinDigits(const Byte* b, Int bLength, Numeric numeric);
private Int calcInteger(Long* result, Numeric numeric);
private Long calcHexNumber(Numeric numeric);
private NumberLexResult lexNumber(S inp, Reduction* r);
private Bool reduceAdd(S line, OUT Reduction* result);
private Bool reduceMultiply(S line, OUT Reduction* result);
private Bool reduceMax(S line, OUT Reduction* result);
private Bool reduceMin(S line, OUT Reduction* result);
private Bool reduceAvg(S line, OUT Reduction* result);
private Bool reduceJoin(S line, OUT Reduction* result);
private void processByteStream(OUT Reduction* result, ReducerOfLine reducer, FILE* fp);
private void processFileStream(OUT TaskDescription* task, ReducerOfLine reducer);
private void printErrorMessage(ErrorMessage em);
private Bool readPossiblyEscapedChar(OUT S* p, OUT Unt* result);
private Bool readLongOption(Text arg, OUT TaskDescription* td);
private TaskDescription getCommandParams(int argc, Arr(Arr(char)) argv);
//}}}
//{{{lexical analysis

#define aDigit0       48
#define aDigit9       57
#define aALower       97
#define aFLower      102
#define aAUpper       65
#define aFUpper       70

// The ASCII notation for the highest signed 64-bit integer abs value, 9_223_372_036_854_775_807
private Byte const
maxInt[19] = {
	9, 2, 2, 3, 3, 7, 2, 0, 3, 6,
	8, 5, 4, 7, 7, 5, 8, 0, 7
};

private Bool
isDigit(Byte a) {
	return a >= aDigit0 && a <= aDigit9;
}

private void
lexerError0(Reduction* r, S fixed, S dynamic) {
	r->tp = RES_ERROR;
	r->em.fixed = text(fixed);
	r->em.dynamic = copyStr(dynamic);
}

#define VALIDATEL(cond, fixed, dyn) if (!(cond)) { lexerError0(r, fixed, dyn); return result; }

private void
pushInnumeric(Byte newByte, Numeric numeric) {
	numeric.c[numeric.len++] = newByte;
}

private NumberLexResult
decNumber(S s, Reduction* r, Bool isNegative) {
//Lex a decimal numeric literal (integer or floating-point). Add a token.
//TODO: add support for the '1.23E4' format
	static Byte digits[64];
	Numeric numeric = (Numeric){digits, 0};

	if (s[0] == ZERO) {
		return (NumberLexResult){.tp = RES_ERROR};
	}

   NumberLexResult result = {};
	Unt digitsAfterDot = 0; // this is relative to first digit, so it includes the leading zeroes
	Bool metDot = false;
	Bool metNonzero = false;
	Unt maximumInd = 64;
	Unt j;
	for (j = isNegative ? 1 : 0; j < maximumInd; j++) {
		Byte cByte = s[j];

		if (isDigit(cByte)) {
			if (metNonzero) {
				pushInnumeric(cByte - aDigit0, numeric);
			} ei (cByte != aDigit0) {
				metNonzero = true;
				pushInnumeric(cByte - aDigit0, numeric);
			}
			if (metDot) {
				digitsAfterDot++;
			}
		} ei (cByte == '.') {
			if (!isDigit(s[j + 1])) {
				// this dot is not a part of the number
				result.tp = RES_ERROR;
				break;
			}
			VALIDATEL(!metDot, "Multiple dots in number!", "");
			metDot = true;
		} else {
			break;
		}
		j++;
	}

	if (result.tp == RES_ERROR) {
		return result;
	}

	VALIDATEL(j < maximumInd, "Numeric width exceeded", "");

	if (metDot) {
		S afterParse;
		double floatingValue = strtod(s, (char**)&afterParse);
		VALIDATEL(afterParse > s, "Error parseing floating-point number", "");
		result.c.doubleVal = floatingValue;
	} else {
		Long resultValue = 0;
		Int errorCode = calcInteger(&resultValue, numeric);
		VALIDATEL(errorCode == 0, "Numeric width exceeded", "")

		if (isNegative) resultValue = -resultValue;
		result.c.longVal = resultValue;
	}
}

private NumberLexResult
hexNumber(S s, Reduction* r, Bool isNegative) {
//Lexes a hexadecimal numeric literal (integer or floating-point)
//Examples of accepted expressions: 0xCAFE'BABE, 0xdeadbeef, 0x123'45A
//Examples of NOT accepted expressions: 0xCAFE'babe, 0x'deadbeef, 0x123'
//Checks that the input fits into a signed 64-bit fixnum.
//TODO add floating-point literals like 0x12FA
	static Byte digits[64];

	if (s[0] == ZERO) {
		return (NumberLexResult){.tp = RES_ERROR};
	}
	Numeric numeric = (Numeric){digits, 0};
	NumberLexResult result = {};
	Int j = 0;
	for (j = 0; s[j] != ZERO; j++) {
		Byte cByte = s[j];
		if (isDigit(cByte)) {
			pushInnumeric(cByte - aDigit0, numeric);
		} ei ((cByte >= aALower && cByte <= aFLower)) {
			pushInnumeric(cByte - aALower + 10, numeric);
		} ei ((cByte >= aAUpper && cByte <= aFUpper)) {
			pushInnumeric(cByte - aAUpper + 10, numeric);
		} else {
			break;
		}
		VALIDATEL(numeric.len <= 16, "Numeric binary width exceeded", "")
		j++;
	}
	result.c.longVal = calcHexNumber(numeric);
	return result;
}

private Long
calcIntegerWithinLimits(Numeric numeric) {
	Long powerOfTen = (Long)1;
	Long result = 0;
	Int j = numeric.len - 1;

	Int loopLimit = -1;
	while (j > loopLimit) {
		result += powerOfTen*numeric.c[j];
		powerOfTen *= 10;
		j--;
	}
	return result;
}

private Bool
integerWithinDigits(const Byte* b, Int bLength, Numeric numeric) {
//Is the current numeric <= b if they are regarded as arrays of decimal digits (0 to 9)?
	if (numeric.len != bLength)
		return (numeric.len < bLength);
	for (Int j = 0; j < numeric.len; j++) {
		if (numeric.c[j] < b[j]) return true;
		if (numeric.c[j] > b[j]) return false;
	}
	return true;
}

private Int
calcInteger(Long* result, Numeric numeric) {
	if (numeric.len > 19 || !integerWithinDigits(maxInt, sizeof(maxInt), numeric)) return -1;
	*result = calcIntegerWithinLimits(numeric);
	return 0;
}

private Long
calcHexNumber(Numeric numeric) {
	Long result = 0;
	Long powerOfSixteen = 1;
	Int j = numeric.len - 1;

	// If the literal is full 16 bits long, then its upper sign contains the sign bit
	Int loopLimit = -1;
	while (j > loopLimit) {
		result += powerOfSixteen*numeric.c[j];
		powerOfSixteen = powerOfSixteen << 4;
		j--;
	}
	return result;
}


private NumberLexResult
lexNumber(S s, Reduction* r) {
	Bool isNegative = (s[0] == '-');
	if (isNegative) {
		s++;
	}
	if (s[0] == '0' && s[1] == 'x') {
	   return hexNumber(s + 2, r, isNegative);
	} else {
		return decNumber(s, r, isNegative);
	}
}

// lexNumber
// optional minus, optional "0x", mandatory digit(s), optional dot-with-digits

//}}}
//{{{reducing

private Bool
reduceAdd(S line, OUT Reduction* result) {
   return false; //(Reduction){.tp = RES_ERROR, .c = {.longVal = 15}};
}

private Bool
reduceMultiply(S line, OUT Reduction* result) {
   return false; //(Reduction){.tp = RES_ERROR, .c = {.longVal = 15}};
}

private Bool
reduceMax(S line, OUT Reduction* result) {
   return false; //(Reduction){.tp = RES_ERROR, .c = {.longVal = 15}};
}

private Bool
reduceMin(S line, OUT Reduction* result) {
   return false; //(Reduction){.tp = RES_ERROR, .c = {.longVal = 15}};
}

private Bool
reduceAvg(S line, OUT Reduction* result) {
   return false; //(Reduction){.tp = RES_ERROR, .c = {.longVal = 15}};
}

private Bool
reduceJoin(S line, OUT Reduction* result) {
   return false; //(Reduction){.tp = RES_ERROR, .c = {.longVal = 15}};
}

//}}}
//{{{Bytestreams & arg streams

private void
processByteStream(OUT Reduction* result, ReducerOfLine reducer, FILE* fp) {
	Arr(char) line = null;
	size_t len = 0;
	for (Unt nread; (nread = getline(OUT &line, OUT &len, fp)) != -1; ) {
		if (!reducer(line, OUT result)) {
			break;
		}
	}

	if (line)
		free(line);
}

private void
processFileStream(OUT TaskDescription* task, ReducerOfLine reducer) {
	FILE* fp;
	Bool shouldClose = false;

	//1. Check if a filename/pipe path was passed
	for (int i = 0; i < task->argc; i++) {
		fp = fopen(task->argv[i], "r");
		if (!fp) {
			task->c.tp = RES_ERROR;
			task->c.em = (ErrorMessage){
				.fixed = tConst("Error opening file"), .dynamic = copyStr(task->argv[i])
			};
			return;
		}
		shouldClose = true;
	}

	//2. Read from the stream (works identically for files, pipes, and stdin)
	processByteStream(OUT &(task->c), reducer, fp);

	//3. Only close if we opened it (don't close stdin)
	if (shouldClose) {
		fclose(fp);
	}
}

private void
printErrorMessage(ErrorMessage em) {
	if (em.fixed.len > 0) {
		fwrite(em.fixed.c, 1, em.fixed.len, stdout);
	}
	if (em.dynamic.len > 0) {
		fwrite(em.dynamic.c, 1, em.dynamic.len, stdout);
	}
}


//}}}
//{{{ Main

Text errMsg = empty;

#define VERSION "1"

//{{{ Command line

private Bool
readPossiblyEscapedChar(OUT S* p, OUT Unt* result) {
	if (*p[0] == '\\') {
		if (*p[1] == 't') {
			*result = '\t';
			*p += 2;
			return true;
		} ei (*p[1] == 'n') {
			*result = '\n';
			*p += 2;
			return true;
		} else {
			return false;
		}
	} else {
		*result = *p[0];
		*p++;
		return true;
	}
}

//Available options: `join=",;"`, `max`, `min`, `avg`
private Bool
readLongOption(Text arg, OUT TaskDescription* td) {
	if (eq(arg, tConst("max"))) {
		td->c.operator = OP_MAX;
		return true;
	} ei (eq(arg, tConst("min"))) {
		td->c.operator = OP_MIN;
		return true;
	} ei (eq(arg, tConst("avg"))) {
		td->c.operator = OP_AVG;
		return true;
	} ei (startsWith(arg, tConst("join=")) && arg.len > 5) {
		Text joinVal = (Text){arg.c + 5, arg.len - 5};
		if (eq(joinVal, tConst("ascii"))) {
			td->c.j0 = 0x1f;
			td->c.j1 = 0x1e;
			return true;
		}
		if (joinVal.len < 3 || joinVal.c[0] != '"' || joinVal.c[joinVal.len - 1] != '"') {
			return false;
		}
		joinVal = (Text){joinVal.c + 1, joinVal.len - 2}; // lose the quotes
		S p = joinVal.c;
		S sentinel = joinVal.c + joinVal.len;
		if (readPossiblyEscapedChar(OUT &p, OUT &(td->c.j0))) {
			if (p == sentinel) {
				td->c.j1 = '\n';
			} else {
				return readPossiblyEscapedChar(OUT &p, OUT &(td->c.j1));
			}
		} else {
			return false;
		}
	}
	return false;
}

//Process the option. There must be exactly one command-line option
private TaskDescription
getCommandParams(int argc, Arr(Arr(char)) argv) {
	if (argc < 2) {
		return (TaskDescription){
			.c = (Reduction){
				.tp = RES_ERROR,
				.em = (ErrorMessage){tConst("Require exactly 1 option, found no options"), empty},
			}
		};
	}
	TaskDescription task;
	Text arg = text(argv[1]);
	if (arg.c[0] != '-') {
		task.c.em = (ErrorMessage){text("Require exactly one option"), empty};
	}

	if (arg.len == 1) {
		task.c.em = (ErrorMessage){copyStr("Empty option `-`!"), empty};
		return task;
	} ei (arg.len == 2) {
		if (arg.c[1] == 'v') {
			task.whatToDo = whatToDoPrintVersion;
			return task;
		} ei (arg.c[1] == '+') {
			task.whatToDo = whatToDoReduce;
			task.c.operator = arg.c[2] == 'u' ? OP_ADD_UNSIGNED : OP_ADD;
			return task;
		} ei (arg.c[1] == '*') {
			task.whatToDo = whatToDoReduce;
			task.c.operator = arg.c[2] == 'u' ? OP_MULTIPLY_UNSIGNED : OP_MULTIPLY;

			return task;
		}
	} ei (arg.c[1] == '-') {
		if (readLongOption((Text){arg.c + 2, arg.len - 2}, OUT &task)) {
			task.whatToDo = whatToDoReduce;
		} else {
			task.c.em = (ErrorMessage){tConst("Unknown long option"), empty};
		}
		return task;
	} else {
		task.c.em = (ErrorMessage){tConst("Unknown option: "), copyStr(argv[1])};
		return task;
	}
	//handle the possible `--` before the arguments
	if (argc > 2 && eq(text(argv[2]), tConst("--"))) {
		task.argc = argc - 3;
		task.argv = (Arr(S))(argv + 3);
	} else {
		task.argc = argc - 2;
		task.argv = (Arr(S))(argv + 2);
	}
	return task;
}

//}}}

void run(TaskDescription* task) {
	switch (task->whatToDo) {
	case whatToDoReduce: {
		ReducerOfLine reducer;
		switch(task->c.operator) {
		case OP_ADD: reducer = &reduceAdd; break;
		case OP_ADD_UNSIGNED: reducer = &reduceAdd; break;
		case OP_MULTIPLY: reducer = &reduceMultiply; break;
		case OP_MULTIPLY_UNSIGNED: reducer = &reduceMultiply; break;
		case OP_MAX: reducer = &reduceMax; break;
		case OP_MIN: reducer = &reduceMin; break;
		case OP_AVG: reducer = &reduceAvg; break;
		case OP_JOIN: reducer = &reduceJoin; break;
		}
		if (task->argc > 0) {
			processFileStream(OUT task, reducer);
		} else {
			processByteStream(OUT &(task->c), reducer, stdin);
		}

		if (task->c.tp == RES_ERROR) {
			printErrorMessage(task->c.em);
		} ei (task->c.operator == OP_JOIN) {
			//the joined text has already been printed to stdout, nothing to do
		} else {
			//the non-text operators have produced a number, need to print it
		}
		break;
	}
	case whatToDoPrintVersion: {
		printf("%d\n", VERSION);
		break;
	}
	}
}

int main(int argc, char** argv) {
	//Arena* a = createArena();

	TaskDescription task = getCommandParams(argc, argv);
	if (task.c.tp == RES_ERROR) {
		printErrorMessage(task.c.em);
		return 1;
	}

	run(OUT &task);

	cleanup:
	//deleteArena(a);
	return 0;
}

//}}}
