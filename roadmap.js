(() => {
  const roadmap = document.querySelector(".himii-roadmap");
  if (!roadmap) return;

  for (const link of roadmap.querySelectorAll(".roadmap-overview a")) {
    const section = roadmap.querySelector(link.hash);
    const statuses = section.querySelectorAll(".roadmap-status");
    let completed = 0;
    for (const status of statuses) {
      const label = status.textContent.trim();
      if (label === "已完成") {
        status.classList.add("is-complete");
        completed++;
      } else if (label === "部分完成") {
        status.classList.add("is-partial");
      }
    }
    const count = document.createElement("b");
    count.textContent = completed + " / " + statuses.length + " 项已完成";
    const progress = document.createElement("progress");
    progress.max = statuses.length;
    progress.value = completed;
    progress.setAttribute("aria-label", section.querySelector("h2").textContent);
    link.append(count, progress);
  }
})();
