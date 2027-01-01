# Data of the trial of the implicit language

These files belong to the [trial](../2026-12-31-implicit-language-trial.md).

- **`programs/`** has the last program of each run, named after its task and model.
- **`results.json`** has, for each run, the number of builds and views, the targets met and missed, the agent's last message, and its answer to the closing questions.
  - For q2, the target `piers` is listed as missed. That is a mistake of the judge, which looked above the top of the piers.
- **`new-tasks/`** has the six tasks written for the trial, their checks, and two solutions for each.
  - `checks_new.py` needs the judge of the experiment, which isn't in the repository.
- The manual that the agents got is `docs/implicit-language.md` at commit `8f8cdd3b`. It has been corrected since.
- **`instruction.md`** and **`questions.md`** are the texts that the agents got besides the manual and the task.
- The six old tasks are in the [second set of the experiment](../2026-12-29-implicit-experiment-data/tasks-2.json).
