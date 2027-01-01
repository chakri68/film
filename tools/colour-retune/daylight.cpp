// Tunes only what Day 160D does not share with Night 500T: its sensitivities and the contrast of its outer layers.
// Needs -DGMAX=2.75 -DLPEN=0.8, as search.cpp. Usage: daylight SECONDS PROFILE_DIR
#define main search_main
#include "search.cpp"
#undef main
int main(int, char** argv) {
  const Files files = readProfileDir(argv[2]);
  std::vector<Par> mine{{"red peak", 650, 630, 660}, {"red left", 30, 22, 36}, {"green peak", 550.9, 540, 556}, {"green left", 26, 20, 32}, {"green right", 18, 15, 28},
                        {"blue peak", 450, 440, 460}, {"blue right", 18, 15, 28}, {"red gamma", .951, .85, 1.1}, {"blue gamma", 1.162, .95, 1.3}};
  const double gamma = .60;
  auto film = [&](const V& q) {
    Files f = files;
    Json s = f["day-160d.json"];
    s["sensitivity"] = {bump(q[0], q[1], 20, 1), bump(q[2], q[3], q[4], 1), bump(q[5], 30, q[6], 1)};
    auto cv = [&](double g, double sh) { Json o = Json::array(); for (double k : {q[7], 1., q[8]}) o.push_back(knots(-3.4, 3.6, .1, g * k, -1.45 + sh, 2.5, .17)); return o; };
    s["curves"] = {{"normal", cv(gamma, 0)}, {"push-one", cv(gamma * 1.2, -.12)}, {"pull-one", cv(.5, .08)}};
    f["night-500t.json"] = s;  // the tool above judges whatever is under this name
    f.erase("day-160d.json");
    return f;
  };
  V best;
  for (auto& p : mine) best.push_back(p.v);
  printf("Night 500T under its own light\n%s", (judge(files, tune, true).log + judge(files, held, true).log).c_str());
  const R first = judge(film(best), tune, true);
  printf("Day 160D with the night film's sensitivities\n%sheld back\n%s", first.log.c_str(), judge(film(best), held, true).log.c_str());
  double score = first.score;
  const auto t0 = std::chrono::steady_clock::now();
  const double budget = atof(argv[1]);
  auto passed = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
  std::mutex m;
  std::vector<std::thread> threads;
  int trials = 0;
  for (int k = 0; k < 6; ++k) threads.emplace_back([&, k] {
    std::mt19937 r(k + 1);
    std::normal_distribution<double> n;
    while (passed() < budget) {
      V q;
      { std::lock_guard l(m); q = best; }
      const double size = .2 * std::pow(.03, passed() / budget);
      for (size_t i = 0; i < q.size(); ++i) if (r() % 3 == 0) q[i] = std::clamp(q[i] + n(r) * size * (mine[i].hi - mine[i].lo), mine[i].lo, mine[i].hi);
      const double s = judge(film(q), tune, false).score;
      std::lock_guard l(m);
      ++trials;
      if (s < score) score = s, best = q;
    }
  });
  for (auto& t : threads) t.join();
  for (size_t i = 0; i < best.size(); ++i) best[i] = std::round(best[i] * (best[i] > 10 ? 10 : 1000)) / (best[i] > 10 ? 10 : 1000);
  printf("after %d trials: %.2f from %.2f\n%sheld back\n%s", trials, score, first.score, judge(film(best), tune, true).log.c_str(), judge(film(best), held, true).log.c_str());
  for (size_t i = 0; i < best.size(); ++i) printf("%s %g\n", mine[i].n, best[i]);
}
