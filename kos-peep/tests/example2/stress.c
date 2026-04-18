int g;

int add(int a, int b) {
    return a + b;
}

void loop(int n) {
    for (int i = 0; i < n; i++) {
        g += i;
    }
}

char strlen_impl(const char *s) {
    const char *p = s;
    while (*p) p++;
    return (char)(p - s);
}

int main(void) {
    int r = add(3, 4);
    loop(10);
    return r + g;
}
