#ifndef QIO_STARTUP_PROFILE_H
#define QIO_STARTUP_PROFILE_H

// Opt-in startup diagnostics. Set QIO_STARTUP_PROFILE to an absolute TSV path.
// All modules use the engine's millisecond clock, so their events can be merged.
// Scope durations are inclusive; nested scopes must not be added together.
#include <stdio.h>
#include <stdlib.h>

inline FILE *QioProfileFile() {
	static bool initialized = false;
	static FILE *file = 0;
	if (!initialized) {
		initialized = true;
		const char *path = getenv("QIO_STARTUP_PROFILE");
		if (path && path[0]) file = fopen(path, "ab");
	}
	return file;
}

inline bool QioProfileEnabled() { return QioProfileFile() != 0; }

inline void QioProfileWrite(const char *kind, int start, int duration, const char *name) {
	FILE *file = QioProfileFile();
	if (!file) return;
	char escaped[8192];
	size_t n = 0;
	for (const char *p = name; *p && n + 3 < sizeof(escaped); ++p) {
		if (*p == '\n' || *p == '\r' || *p == '\t') {
			escaped[n++] = '\\';
			escaped[n++] = *p == '\n' ? 'n' : (*p == '\r' ? 'r' : 't');
		} else {
			escaped[n++] = *p;
		}
	}
	escaped[n] = 0;
	fprintf(file, "%s\t%d\t%d\t%s\n", kind, start, duration, escaped);
	fflush(file);
}

typedef int (*qioProfileClock_t)();

inline void QioProfileMark(const char *name, qioProfileClock_t clock) {
	if (QioProfileEnabled()) QioProfileWrite("mark", clock(), 0, name);
}

class qioStartupProfileScope_c {
	const char *name;
	qioProfileClock_t clock;
	int start;
	bool enabled;
public:
	qioStartupProfileScope_c(const char *label, qioProfileClock_t timer)
		: name(label), clock(timer), start(0), enabled(QioProfileEnabled()) {
		if (enabled) start = clock();
	}
	~qioStartupProfileScope_c() {
		if (enabled) QioProfileWrite("scope", start, clock() - start, name);
	}
private:
	qioStartupProfileScope_c(const qioStartupProfileScope_c &);
	qioStartupProfileScope_c &operator=(const qioStartupProfileScope_c &);
};

#define QIO_PROFILE_JOIN_INNER(a, b) a##b
#define QIO_PROFILE_JOIN(a, b) QIO_PROFILE_JOIN_INNER(a, b)
#define QIO_PROFILE_SCOPE(name, clock) qioStartupProfileScope_c QIO_PROFILE_JOIN(qioProfileScope_, __LINE__)(name, clock)
#define QIO_PROFILE_CALL(name, clock, expression) do { QIO_PROFILE_SCOPE(name, clock); expression; } while (0)

#endif
