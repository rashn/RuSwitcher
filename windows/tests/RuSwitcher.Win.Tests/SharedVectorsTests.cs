using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using RuSwitcher.Win.Core;
using Xunit;

namespace RuSwitcher.Win.Tests;

/// <summary>Runs the cross-platform vectors from shared/testdata (format: shared/testdata/README.md)
/// against the Windows verdict logic, so "every platform passes the same vectors" is checked, not
/// just stated. Key → text rendering needs the OS layouts and is covered by DeadKeysTests.</summary>
public class SharedVectorsTests
{
    /// <summary>Cases this platform does not implement yet, with the reason. Keep it short: a gap
    /// here is a known divergence from the shared contract, not a place to park failures.</summary>
    private static readonly Dictionary<string, string> KnownGaps = new()
    {
        // Windows has no ShortWords signal: every 1–2 letter word is declined (fails closed).
        ["shortwords-el-converts"] = "no ShortWords on Windows",
        ["shortwords-ru-en-unchanged"] = "no ShortWords on Windows",
    };

    public sealed record Case(string File, string Name, string Typed, string Converted,
        string Src, string Dst, string Verdict, Dictionary<string, HashSet<string>> Dict)
    {
        public override string ToString() => $"{File}:{Name}";
    }

    private static IEnumerable<Case> Load()
    {
        string dir = Path.Combine(AppContext.BaseDirectory, "testdata");
        foreach (string path in Directory.GetFiles(dir, "*.txt").OrderBy(p => p))
        {
            string file = Path.GetFileName(path);
            foreach (string raw in File.ReadLines(path))
            {
                string line = raw.Trim();
                if (line.Length == 0 || line.StartsWith('#')) continue;
                string[] f = line.Split(" | ");
                if (f.Length != 7) throw new FormatException($"{file}: expected 7 columns: {line}");
                string[] route = f[2].Split('>');
                var dict = new Dictionary<string, HashSet<string>>();
                if (f[6] != "-")
                    foreach (string group in f[6].Split(' ', StringSplitOptions.RemoveEmptyEntries))
                    {
                        string[] kv = group.Split(':', 2);
                        dict[kv[0]] = kv[1].Split(',').ToHashSet();
                    }
                yield return new Case(file, f[0], f[3], f[4], route[0], route[1], f[5], dict);
            }
        }
    }

    public static IEnumerable<object[]> VerdictCases() =>
        Load().Where(c => c.Verdict != "-" && !KnownGaps.ContainsKey(c.Name)).Select(c => new object[] { c });

    [Theory]
    [MemberData(nameof(VerdictCases))]
    public void Verdict_matches_shared_vector(Case c)
    {
        bool converts = AutoConverter.ShouldConvertPure(c.Typed, c.Converted, c.Src, c.Dst,
            caps: false, dictAvailable: true,
            (word, tag) => c.Dict.TryGetValue(tag, out var words) && words.Contains(word),
            new List<string>(), new List<string>());
        Assert.Equal(c.Verdict == "switch", converts);
    }

    [Fact]
    public void Vectors_are_present_and_well_formed()
    {
        var cases = Load().ToList();
        Assert.NotEmpty(cases);
        Assert.All(cases, c => Assert.Contains(c.Verdict, new[] { "switch", "keep", "undecided", "-" }));
        Assert.Equal(cases.Count, cases.Select(c => c.Name).Distinct().Count());
        // A known gap must point at a real case, or it silently hides nothing.
        Assert.All(KnownGaps.Keys, name => Assert.Contains(cases, c => c.Name == name));
    }
}
