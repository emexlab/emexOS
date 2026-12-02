#define _GNU_SOURCE
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static char **wanted;
static int *found;
static int nwanted;

static void die(const char *what)
{
    fprintf(stderr, "pkgdetails: %s\n", what);
    exit(1);
}

static char *copy(const char *s)
{
    char *c = strdup(s);
    if(c == NULL)
    {
        die("out of memory");
    }
    return c;
}

static int wanted_index(const char *name)
{
    for(int i = 0; i < nwanted; i++)
    {
        if(strcmp(wanted[i], name) == 0)
        {
            return i;
        }
    }
    return -1;
}

static void set_wanted(char **names, int count)
{
    wanted = names;
    nwanted = count;
    found = calloc(count + 1, sizeof(int));
    if(found == NULL)
    {
        die("out of memory");
    }
}

static FILE *open_packages(const char *path)
{
    FILE *f = fopen(path, "r");
    if(f == NULL)
    {
        perror(path);
        exit(1);
    }
    return f;
}

static size_t chomp(char *line, ssize_t len)
{
    while(len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
    {
        line[--len] = 0;
    }
    return (size_t)len;
}

static const char *field_value(const char *line, const char *field)
{
    size_t n = strlen(field);
    if(strncasecmp(line, field, n) != 0)
    {
        return NULL;
    }
    line += n;
    while(*line == ' ' || *line == '\t')
    {
        line++;
    }
    return line;
}

static void set(char **to, const char *value)
{
    free(*to);
    *to = copy(value);
}

static int compare_lines(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static void details(int unique, const char *field, const char *mirror, const char *path)
{
    FILE *f = open_packages(path);
    const char *sumname = getenv("DEBOOTSTRAP_CHECKSUM_FIELD");
    char sumfield[64];
    char *line = NULL;
    size_t cap = 0;
    ssize_t len;
    char *pkg = copy(""), *ver = copy(""), *arc = copy(""), *fil = copy("");
    char *chk = copy(""), *siz = copy(""), *val = NULL;
    char **lines = calloc(nwanted + 1, sizeof(char *));
    int end = 0;

    if(lines == NULL)
    {
        die("out of memory");
    }
    snprintf(sumfield, sizeof(sumfield), "%s:", sumname ? sumname : "");

    while(!end)
    {
        const char *v;
        len = getline(&line, &cap, f);
        if(len < 0)
        {
            end = 1;
            line = line ? line : copy("");
            line[0] = 0;
        }
        else
        {
            chomp(line, len);
        }

        if(line[0] == 0)
        {
            int i = val ? wanted_index(val) : -1;
            if(i >= 0)
            {
                char *out;
                if(asprintf(&out, "%s %s %s %s %s %s %s", pkg, ver, arc, mirror, fil, chk, siz) < 0)
                {
                    die("out of memory");
                }
                found[i] = 1;
                if(unique)
                {
                    free(lines[i]);
                    lines[i] = out;
                }
                else
                {
                    puts(out);
                    free(out);
                }
            }
            free(val);
            val = NULL;
            continue;
        }
        if(line[0] == ' ' || line[0] == '\t')
        {
            continue;
        }
        if((v = field_value(line, field)) != NULL)
        {
            set(&val, v);
        }
        if((v = field_value(line, "Package:")) != NULL)
        {
            set(&pkg, v);
        }
        else if((v = field_value(line, "Version:")) != NULL)
        {
            set(&ver, v);
        }
        else if((v = field_value(line, "Architecture:")) != NULL)
        {
            set(&arc, v);
        }
        else if((v = field_value(line, "Filename:")) != NULL)
        {
            set(&fil, v);
        }
        else if((v = field_value(line, "Size:")) != NULL)
        {
            set(&siz, v);
        }
        else if(sumfield[1] != 0 && (v = field_value(line, sumfield)) != NULL)
        {
            set(&chk, v);
        }
    }
    fclose(f);

    if(unique)
    {
        char **sorted = calloc(nwanted + 1, sizeof(char *));
        int n = 0;
        if(sorted == NULL)
        {
            die("out of memory");
        }
        for(int i = 0; i < nwanted; i++)
        {
            if(lines[i] != NULL)
            {
                sorted[n++] = lines[i];
            }
        }
        qsort(sorted, n, sizeof(char *), compare_lines);
        for(int i = 0; i < n; i++)
        {
            puts(sorted[i]);
        }
        for(int i = 0; i < nwanted; i++)
        {
            /* a name that was given twice is one name */
            if(!found[i] && wanted_index(wanted[i]) == i)
            {
                printf("%s -\n", wanted[i]);
            }
        }
    }
}

/* one dependency out of a list: without "| other", "(>= version)" and ":arch" */
static void add_dependency(char *dep, char ***list, int *count, int *room)
{
    char *p;
    while(isspace((unsigned char)*dep))
    {
        dep++;
    }
    if((p = strchr(dep, '|')) != NULL)
    {
        *p = 0;
    }
    if((p = strchr(dep, '(')) != NULL)
    {
        *p = 0;
    }
    if((p = strchr(dep, ':')) != NULL)
    {
        *p = 0;
    }
    p = dep + strlen(dep);
    while(p > dep && isspace((unsigned char)p[-1]))
    {
        *--p = 0;
    }
    if(*dep == 0)
    {
        return;
    }
    if(*count == *room)
    {
        *room = *room ? *room * 2 : 64;
        *list = realloc(*list, *room * sizeof(char *));
        if(*list == NULL)
        {
            die("out of memory");
        }
    }
    (*list)[(*count)++] = copy(dep);
}

static void getdeps(const char *path)
{
    FILE *f = open_packages(path);
    char *line = NULL;
    size_t cap = 0;
    ssize_t len;
    char **deps = NULL;
    int count = 0, room = 0, in = 0;

    while((len = getline(&line, &cap, f)) >= 0)
    {
        const char *v;
        chomp(line, len);
        if(line[0] == 0)
        {
            in = 0;
        }
        else if(strncmp(line, "Package: ", 9) == 0)
        {
            in = wanted_index(line + 9) >= 0;
        }
        else if(in && ((v = strncmp(line, "Depends: ", 9) == 0 ? line + 9 : NULL) != NULL ||
                       (v = strncmp(line, "Pre-Depends: ", 13) == 0 ? line + 13 : NULL) != NULL))
        {
            char *list = copy(v), *at = list, *comma;
            while(at != NULL)
            {
                comma = strchr(at, ',');
                if(comma != NULL)
                {
                    *comma++ = 0;
                }
                add_dependency(at, &deps, &count, &room);
                at = comma;
            }
            free(list);
        }
    }
    fclose(f);

    if(count > 0)
    {
        qsort(deps, count, sizeof(char *), compare_lines);
    }
    for(int i = 0; i < count; i++)
    {
        if(i == 0 || strcmp(deps[i], deps[i - 1]) != 0)
        {
            puts(deps[i]);
        }
    }
}

static void stanzas(const char *path)
{
    FILE *f = open_packages(path);
    char *line = NULL, *stanza = NULL;
    size_t cap = 0, used = 0, room = 0;
    ssize_t len;
    int in = 0, end = 0;

    while(!end)
    {
        size_t n;
        len = getline(&line, &cap, f);
        if(len < 0)
        {
            end = 1;
            n = 0;
        }
        else
        {
            n = chomp(line, len);
        }
        if(n == 0)
        {
            if(in && used > 0)
            {
                fwrite(stanza, 1, used, stdout);
                putchar('\n');
            }
            in = 0;
            used = 0;
            continue;
        }
        if(strncmp(line, "Package: ", 9) == 0 && wanted_index(line + 9) >= 0)
        {
            in = 1;
        }
        if(used + n + 2 > room)
        {
            room = (used + n + 2) * 2;
            stanza = realloc(stanza, room);
            if(stanza == NULL)
            {
                die("out of memory");
            }
        }
        memcpy(stanza + used, line, n);
        used += n;
        stanza[used++] = '\n';
    }
    fclose(f);
}

static void wget_percent(int argc, char **argv)
{
    long from = atol(argv[0]), to = atol(argv[1]);
    long value = 0;
    int allowed = 0, c;

    while((c = getchar()) != EOF)
    {
        if(isspace(c))
        {
            allowed = 1;
        }
        else if(allowed && isdigit(c))
        {
            value = value * 10 + (c - '0');
        }
        else if(allowed && c == '%')
        {
            printf("P: %ld %s", (long)(value / 100.0 * (to - from) + from), argv[2]);
            if(argc == 4)
            {
                printf(" %s", argv[3]);
            }
            putchar('\n');
            fflush(stdout);
            value = 0;
        }
        else
        {
            value = 0;
            allowed = 0;
        }
    }
}

int main(int argc, char **argv)
{
    if(argc >= 5 && strcmp(argv[1], "WGET%") == 0 && argc <= 6)
    {
        wget_percent(argc - 2, argv + 2);
    }
    else if(argc >= 3 && strcmp(argv[1], "GETDEPS") == 0)
    {
        set_wanted(argv + 3, argc - 3);
        getdeps(argv[2]);
    }
    else if(argc >= 4 && strcmp(argv[1], "PKGS") == 0)
    {
        set_wanted(argv + 4, argc - 4);
        details(1, "Package:", argv[2], argv[3]);
    }
    else if(argc >= 5 && strcmp(argv[1], "FIELD") == 0)
    {
        set_wanted(argv + 5, argc - 5);
        details(0, argv[2], argv[3], argv[4]);
    }
    else if(argc >= 3 && strcmp(argv[1], "STANZAS") == 0)
    {
        set_wanted(argv + 3, argc - 3);
        stanzas(argv[2]);
    }
    else
    {
        fprintf(stderr, "usage: pkgdetails PKGS mirror packagesfile pkgs..\n"
                        "   or: pkgdetails FIELD field mirror packagesfile pkgs..\n"
                        "   or: pkgdetails GETDEPS packagesfile pkgs..\n"
                        "   or: pkgdetails STANZAS packagesfile pkgs..\n"
                        "   or: pkgdetails WGET%% low high end reason\n");
        return 1;
    }
    return 0;
}
