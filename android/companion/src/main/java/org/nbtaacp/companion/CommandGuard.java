package org.nbtaacp.companion;

import java.util.ArrayList;
import java.util.List;
import java.util.Set;

final class CommandGuard {
    private static final Set<String> CHANGES = Set.of("rm", "rmdir", "mv", "cp", "touch", "mkdir", "chmod", "ln");
    private static final Set<String> READS = Set.of("uname", "test", "ls", "cksum", "cat", "pidin", "grep", "sed",
            "true", "sloginfo", "tail");
    private static final Set<String> OTHERS = Set.of("cd", "echo", "slay");
    private static final Set<String> PROGRAMS = Set.of("native_service", "nbt_cluster", "nbt_remote");
    private static final Set<String> SEPARATORS = Set.of("&&", "||", ";", "(", ")", "|", "&");
    private static final String OPERATORS = "();<>|&";
    private static final List<String> FOLDERS = List.of(Installer.RT_DIR, Installer.PLUGIN_DIR,
            Installer.SLOT_LINK, Installer.SLOT_INFO);

    private static final class Command {
        final List<String> words = new ArrayList<>();
        final List<String> targets = new ArrayList<>();
        String after;
    }

    static String refused(String line) {
        // ssh_reset uses shell variables. Permit only the exact constant from the installer.
        if (Installer.REBOOT_COMMAND.equals(line)) return null;
        List<Command> commands;
        try {
            commands = commands(line);
        } catch (IllegalArgumentException e) {
            return e.getMessage();
        }
        String cwd = null;
        String last = "&&";
        for (Command c : commands) {
            if (!last.equals("&&")) cwd = null;
            last = c.after;
            for (String target : c.targets) {
                if (target.equals("/dev/null")) continue;
                String problem = outside(target, cwd);
                if (problem != null) return "writes " + problem;
            }
            if (c.words.isEmpty()) continue;
            String verb = c.words.get(0);
            if (!CHANGES.contains(verb) && !READS.contains(verb) && !OTHERS.contains(verb)) {
                return "a program the installer does not run: " + verb;
            }
            if (verb.equals("sed") && (c.words.size() < 2 || !c.words.get(1).equals("1q"))) {
                return "an unsupported sed expression";
            }
            List<String> args = new ArrayList<>();
            for (String word : c.words.subList(1, c.words.size())) {
                if (!word.startsWith("-")) args.add(word);
            }
            if (verb.equals("cd")) {
                if (args.size() != 1) return "cd without a folder";
                String problem = outside(args.get(0), cwd);
                if (problem != null) return problem;
                cwd = absolute(args.get(0), cwd);
            } else if (CHANGES.contains(verb)) {
                for (String word : c.words.subList(1, c.words.size())) {
                    if (word.startsWith("-") && !allowedOption(verb, word)) return "unsupported option: " + word;
                }
                if (verb.equals("chmod")) {
                    if (args.isEmpty() || !args.remove(0).matches("[0-7]{3}")) return "invalid file mode";
                }
                if (args.isEmpty()) return verb + " without a path";
                for (String arg : args) {
                    String problem = outside(arg, cwd);
                    if (problem != null) return verb + ": " + problem;
                }
            } else if (verb.equals("slay")) {
                List<String> names = new ArrayList<>();
                for (int i = 1; i < c.words.size(); i++) {
                    String word = c.words.get(i);
                    if (!word.startsWith("-") && !c.words.get(i - 1).equals("-s")) names.add(word);
                }
                if (names.isEmpty() || !PROGRAMS.containsAll(names)) {
                    return "slay of a program that is not ours: " + String.join(" ", c.words);
                }
            }
        }
        return null;
    }

    private static boolean allowedOption(String verb, String option) {
        switch (verb) {
            case "rm": return option.matches("-[fr]+");
            case "mkdir": return option.equals("-p");
            case "ln": return option.equals("-s");
            default: return false;
        }
    }

    static boolean readsOnly(String line) {
        try {
            for (Command c : commands(line)) {
                if (c.targets.stream().anyMatch(t -> !t.equals("/dev/null"))) return false;
                if (!c.words.isEmpty() && !READS.contains(c.words.get(0))) return false;
            }
            return true;
        } catch (IllegalArgumentException e) {
            return false;
        }
    }

    static String quote(String path) {
        return "'" + path.replace("'", "'\"'\"'") + "'";
    }

    private static String outside(String path, String cwd) {
        if (path.chars().anyMatch(c -> "*?[$`~".indexOf(c) >= 0)) {
            return "a wildcard or variable in " + path;
        }
        if (!path.startsWith("/") && cwd == null) return "a relative path without a cd into our folders: " + path;
        for (String part : path.split("/")) {
            if (part.equals(".") || part.equals("..")) return "'.' or '..' in " + path;
        }
        String absolute = absolute(path, cwd);
        for (String folder : FOLDERS) {
            if (absolute.equals(folder) || absolute.startsWith(folder + "/")) return null;
        }
        return "outside our folders: " + absolute;
    }

    private static String absolute(String path, String cwd) {
        return (path.startsWith("/") ? path : cwd + "/" + path).replaceAll("/+", "/").replaceFirst("/$", "");
    }

    private static List<Command> commands(String line) {
        List<Command> result = new ArrayList<>();
        Command command = new Command();
        String redirect = null;
        for (String token : tokens(line)) {
            if (SEPARATORS.contains(token)) {
                if (redirect != null) throw new IllegalArgumentException("redirect without a target");
                command.after = token;
                if (!command.words.isEmpty() || !command.targets.isEmpty()) result.add(command);
                command = new Command();
            } else if (token.equals(">") || token.equals(">>") || token.equals(">&")) {
                if (redirect != null) throw new IllegalArgumentException("redirect without a target");
                redirect = token;
            } else if (token.chars().allMatch(c -> OPERATORS.indexOf(c) >= 0)) {
                throw new IllegalArgumentException("a shell operator the check does not follow: " + token);
            } else if (redirect != null) {
                if (!redirect.equals(">&") || !(token.matches("[0-9]+") || token.equals("-"))) {
                    command.targets.add(token);
                }
                redirect = null;
            } else {
                command.words.add(token);
            }
        }
        return result;
    }

    private static List<String> tokens(String line) {
        List<String> tokens = new ArrayList<>();
        StringBuilder word = new StringBuilder();
        char quote = 0;
        boolean started = false;
        for (int i = 0; i < line.length(); i++) {
            char c = line.charAt(i);
            if (c < 32 || c == 127) throw new IllegalArgumentException("a control character");
            if (quote != '\'' && (c == '`' || line.startsWith("$(", i))) {
                throw new IllegalArgumentException("a command substitution");
            }
            if (quote != '\'' && c == '$') throw new IllegalArgumentException("a variable expansion");
            if (quote == 0 && (c == '\\' || c == '#')) {
                throw new IllegalArgumentException("an unsupported shell character");
            }
            if (quote == 0 && (c == ' ' || OPERATORS.indexOf(c) >= 0)) {
                if (started) tokens.add(checkedWord(word.toString()));
                word.setLength(0);
                started = false;
                if (c != ' ') {
                    int end = i + 1;
                    while (end < line.length() && OPERATORS.indexOf(line.charAt(end)) >= 0) end++;
                    tokens.add(line.substring(i, end));
                    i = end - 1;
                }
            } else if ((c == '\'' || c == '"') && (quote == 0 || c == quote)) {
                quote = quote == 0 ? c : 0;
                started = true;
            } else {
                if (quote == '"' && c == '\\') throw new IllegalArgumentException("an unsupported escape");
                word.append(c);
                started = true;
            }
        }
        if (quote != 0) throw new IllegalArgumentException("cannot read the command (No closing quotation)");
        if (started) tokens.add(checkedWord(word.toString()));
        tokens.add(";");
        return tokens;
    }

    private static String checkedWord(String word) {
        if (word.isEmpty() || word.chars().allMatch(c -> OPERATORS.indexOf(c) >= 0)) {
            throw new IllegalArgumentException("a quoted shell operator or empty word");
        }
        return word;
    }
}
