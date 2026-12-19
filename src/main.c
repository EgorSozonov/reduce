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
typedef bool Boole;
#define private static
#define pub
#define Arr(T) T*
#define null NULL
#define NULLABLE
#define generic(...)
#define create(A, B) create_##A##B
#define ei else if
#define OUT
#define MIN(X, Y) (((X) < (Y)) ? (X) : (Y))
#define MAX(X, Y) (((X) > (Y)) ? (X) : (Y))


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
	int32_t len;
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

pub Boole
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

private void //:ensureCapacityStringBuilder
ensureCapacityStringBuilder(Int neededSpace, StringBuilder* sb) {
	if (neededSpace + sb->len < sb->cap)
		{ return; }
	Int newCap = MAX(sb->len + neededSpace, 2*sb->len);
	Arr(Byte) newContent = allocateArray(newCap, Byte, sb->a);
	memcpy(newContent, sb->c, sb->len);
	sb->cap = newCap;
	sb->c = newContent;
}

private void //:appendStringBuilder
appendStringBuilder(Text a, StringBuilder* sb) {
	ensureCapacityStringBuilder(a.len, sb);
	memcpy(sb->c + sb->len, a.c, a.len);
	sb->len += a.len;
}


private void //:charAppendStringBuilder
charAppendStringBuilder(char c, StringBuilder* sb) {
	ensureCapacityStringBuilder(1, sb);
	sb->c[sb->len] = c;
	sb->len++;
}

private void //:printStringBuilder
printStringBuilder(StringBuilder s) {
	if (s.len == 0)
		{ return; }
	fwrite(s.c, 1, s.len, stdout);
	printf("\n");
}

private Text //:freezeStringBuilder
freezeStringBuilder(StringBuilder* sb) {
	ensureCapacityStringBuilder(1, sb);
	sb->c[sb->len] = '\0';
	return (Text){.c = sb->c, .len = sb->len};
}

private Boole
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

private Text //:concatDirAndSub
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
pub Boole
startsWith(Text haystack, Text needle) {
	if (needle.len > haystack.len) {
		return false;
	} ei (needle.len == 0) {
		return true;
	}

	return memcmp(haystack.c, needle.c, needle.len) == 0;
}

#define eq(a, b) _Generic((a),\
	Text: _Generic((b),\
			Text: eq_Text_Text\
		)\
)(a, b)

//}}}
//{{{ Line utils

void
findLineBounds(Text s, Int startInd, OUT Int* lineStart, OUT Int* lineEnd) {
	Int j;
	for (j = startInd; j < s.len && s.c[j] != '\n'; j++) {
	}
	*lineEnd = j;
	for (j = startInd; j > -1 && s.c[j] != '\n'; j--) {
	}
	*lineStart = j + 1;
}

Boole
compareResults(Text programOutput, Text expectedResult) {
	if (programOutput.len != expectedResult.len) {
		return false;
	} ei (programOutput.len == 0) {
		return true;
	}
	return memcmp(programOutput.c, expectedResult.c, programOutput.len) == 0;
}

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
	OP_MULTIPLY,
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
	ResultType tp;
	union {
		Long longVal;
		Ulong ulongVal;
		double doubleVal;
		S stringVal;
	} c;
} Result;



typedef enum {
	whatToDoPrintVersion,
	whatToDoReduce
} WhatToDo;

//We use 1 or 2 chars to join input strings. The first is mandatory and joins all input
//strings together. The second is optional and joins, if provided, different input files.
typedef enum {
	//JOIN_ASCII, // ASCII symbols 0x1f and 0x1e as join chars
	JOIN_WITH_FILE_JOINER, //an explicit pair of symbols
	JOIN_NO_FILE_JOINER, //one explicit join char
} JoinType;

typedef struct {
	JoinType tp;
	Unt j0;
	Unt j1; //optional
} Joiner;

typedef struct {
	WhatToDo whatToDo;
	Operator operator;
	Joiner joiner;
	Text errMsg;
} TaskDescription;


#define aALower       97
#define aZLower      122
#define aAUpper       65
#define aZUpper       90
#define aDigit0       48
#define aDigit9       57

//}}}
//{{{reducing

private Result
reduce(int argc, Arr(S) args) {
   return (Result){.tp = RES_ERROR, .c = {.longVal = 15}};
}

//}}}
//{{{ Main

Text errMsg = empty;

#define VERSION "1"

//{{{ Command line


//Available options: `join=",;"`, `max`, `min`, `avg`
private Boole
readLongOption(Text arg, OUT TaskDescription* td) {
	if (eq(arg, tConst("max"))) {
		td->operator = OP_MAX;
		return true;
	} ei (eq(arg, tConst("min"))) {
		td->operator = OP_MIN;
		return true;
	} ei (eq(arg, tConst("avg"))) {
		td->operator = OP_AVG;
		return true;
	} ei (startsWith(arg, tConst("join=") && arg.len > 5)) {
		Text joinVal = (Text){arg.c + 5, arg.len - 5};
		if (eq(joinVal, tConst("ascii"))) {
			td.joiner = (Joiner){.tp = JOIN_WITH_FILE_JOINER, .c0 = 0x1f, .c1 = 0x1e};
			return true;
		} ei (joinVal.len == 4 && joinVal.c[0] == '"' && joinVal.c[3] == '"') {
			td.joiner = (Joiner){
				tp = JOIN_WITH_FILE_JOINER, .c0 = joinVal.c[1], .c1 = joinVal.c[2]
			};
			return true;
		} ei (joinVal.len == 3 && joinVal.c[0] == '"' && joinVal.c[2] == '"') {
			td.joiner = (Joiner){ tp = JOIN_NO_FILE_JOINER, .c0 = joinVal.c[1] };
			return true;
		}
	}
	return false;
}

private TaskDescription
getCommandParams(int argc, char** argv, Arena* a) {
	if (argc == 1) { // no arguments to the program
		return (TaskDescription){
			.errMsg = tConst("Arguments required"), .whatToDo = whatToDoPrintVersion
		};
	}
	TaskDescription task = (TaskDescription){
		.whatToDo = whatToDoPrintVersion
	};
	for (Int j = 1; j < argc; j++) {
		char* argCString = argv[j];
		Text arg = text(argCString);
		if (arg.c[0] == '-') {
			if (arg.len == 1) {
				errMsg = tConst("Empty option");
				goto finish;
			} ei (arg.len == 2) {
				if (arg.c[1] == 'v') {
					task.whatToDo = whatToDoPrintVersion;
					goto finish;
				}
			} ei (arg.c[1] == '-') {
				if (!readLongOption((Text){arg.c + 2, arg.len - 2}, OUT &task)) {
					task.errMsg = tConst("Unknown long option");
				}
				task.whatToDo = whatToDoReduce;
				continue;
			}
			errMsg = text("Unknown option");
			goto finish;
		} else {
			if (template.len == 0) {
				template = arg;
			} else {
				errMsg = text("Only 1 input file is allowed");
				goto finish;
			}
		}
	}
finish:
	task.errMsg = errMsg;
	return task;
}

void
printError(Text e) {
	printf("Error: ");
	printString(e);
}

//}}}

void run(TaskDescription task) {
	switch (task.whatToDo) {
	case whatToDoReduce: {
		printHelp();
		break;
	}
	case whatToDoPrintVersion: {
		print(VERSION);
		break;
	}
	}
}

int main(int argc, char** argv) {
	Arena* a = createArena();

	TaskDescription task = getCommandParams(argc, argv, a);
	task.configDir = getConfigDir(a);
	if (task.errMsg.len > 0) {
		printError(task.errMsg);
		return 0;
	}

	mbCreateDir(task.configDir.c);
	run(task);
} else {
	if (errMsg.len > 0)
		{ printError(errMsg); }

	cleanup:
	deleteArena(a);
	return 0;
}

//}}}
