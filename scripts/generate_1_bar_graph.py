import matplotlib.pyplot as plt
import numpy as np
import os
# SPEC Workloads (41 items + Average)
workloads = [
    "bark.coarse_token_gen.1",
    "bark.coarse_token_gen.2",
    "bark.coarse_token_gen.3",
    "bark.coarse_token_gen.4",
    "bark.coarse_token_gen.5",
    "bark.semantic_token_gen.1",
    "bark.semantic_token_gen.2",
    "bark.semantic_token_gen.3",
    "bark.semantic_token_gen.4",
    "bark.semantic_token_gen.5",
    "clip_trace_1",
    "clip_trace_2",
    "clip_trace_3",
    "clip_trace_4",
    "clip_trace_5",
    "llama2.c-llama2_7b.1",
    "llama2.c-llama2_7b.2",
    "llama2.c-llama2_7b.3",
    "llama2.c-llama2_7b.4",
    "llama2.c-llama2_7b.6",
    "llama2.c-llama2_7b.7",
    "llama2.c-llama2_7b.8",
    "llama2.c-llama2_7b.9",
    "llama2.c-llama2_7b.10",
    "llama2.c-llama2_7b.11",
    "llama2.c-llama2_7b.12",
    "llama2.c-llama2_7b.13",
    "llama2.c-llama2_7b.14",
    "llama2.c-llama2_7b.15",
    "llama2.c-llama2_7b.16",
    "llama2.c-stories15M.1",
    "llama2.c-stories15M.2",
    "llama2.c-stories15M.3",
    "llama2.c-stories42M.1",
    "llama2.c-stories42M.2",
    "llama2.c-stories42M.3",
    "llama2.c-stories110M.1",
    "llama2.c-stories110M.2",
    "llama2.c-stories110M.3",
    "sd.cpp-sd-v1-4.ckpt.1",
    "sd.cpp-sd-v1-4.ckpt.2",
    "sd.cpp-sd-v1-4.ckpt.3",
    "sd.cpp-sd-v1-4.ckpt.4",
    "sd.cpp-sd-v1-4.ckpt.5",
    "sd.cpp-v1-5-pruned-emaonly.1",
    "sd.cpp-v1-5-pruned-emaonly.2",
    "sd.cpp-v1-5-pruned-emaonly.3",
    "sd.cpp-v1-5-pruned-emaonly.4",
    "sd.cpp-v1-5-pruned-emaonly.5",
    "sd.cpp-v2-1_768-nonema-pruned.1",
    "sd.cpp-v2-1_768-nonema-pruned.2",
    "sd.cpp-v2-1_768-nonema-pruned.3",
    "sd.cpp-v2-1_768-nonema-pruned.4",
    "sd.cpp-v2-1_768-nonema-pruned.5",
    "vit.cpp-base-ggml-model.1",
    "vit.cpp-base-ggml-model.2",
    "vit.cpp-large-ggml-model.1",
    "vit.cpp-large-ggml-model.2",
    "vit.cpp-large-ggml-model.3",
    "vit.cpp-large-ggml-model.4",
    "whisper_trace_1",
    "whisper_trace_2",
    "whisper_trace_3",
    "whisper_trace_4",
     "whisper_trace_5",
    "whisper_trace_6",
    "whisper_trace_7",
    "whisper_trace_8",
        "Geomean"
]

data = [
1.016815497,
1.010206388,
1.008461707,
1.017683072,
1.039406279,
1.017612796,
1.021237194,
1.085446924,
1.057144825,
1.035993462,
1.003053541,
0.9993248634,
0.99895287,
0.9964849433,
1.002930374,
1.000390097,
1.000446865,
1.000277784,
1.000399718,
1.000151341,
1.000370119,
1.000375614,
1.000349163,
1.000333737,
1.000310324,
1.000361736,
1.000244486,
1.000222755,
1.000343743,
1.000415917,
1.000327857,
1.000630583,
1.000740057,
1.000257335,
1.000559468,
1.00061144,
1.002630366,
1.00257697,
1.002718198,
1.031796859,
1.024711012,
1.000104414,
1.030077842,
1.027703673,
0.9999478169,
1.003442753,
1.01559573,
1.026112451,
0.9999636971,
1.005482471,
1.025773703,
1.024808941,
1.017640612,
1.021724326,
1.003115777,
0.9953519945,
1.003684601,
1.00074538,
0.9969522781,
1.001509609,
1.030873616,
1.030611291,
1.031646919,
1.035931328,
1.030926783,
1.001874464,
1.031617984,
0.9954053167,
1.011218003
]

# Calculate arithmetic average
avg_val = sum(data) / len(data)
plot_workloads  = workloads #+ ["Average"]
plot_data   = data  #+ [avg_val]


# Set parameters according to workspace styles
scale = 1.5
fig_width_pt = 240.94499
inches_per_pt = 1.0 / 72.27
golden_mean = 0.6
fig_width = fig_width_pt * inches_per_pt * scale

params = {
    'figure.dpi': 300,
    'backend': 'ps',
    'axes.labelsize': 5.0 * scale,
    'font.size': 5.0 * scale,
    'legend.fontsize': 4.0 * scale,
    'xtick.labelsize': 2.7 * scale,
    'ytick.labelsize': 4.0 * scale,
    'text.usetex': False,
    'font.family': 'serif',
    #'font.serif': ['Times', 'Times New Roman', 'Liberation Serif'],
    'patch.linewidth': 0.5,
    'patch.edgecolor': 'black',
    'figure.figsize': [fig_width, fig_width * golden_mean * 0.75],
    'figure.autolayout': True,
    'hatch.linewidth': 0.5,
    'hatch.color': 'black',
    'axes.grid': True,
    'axes.axisbelow': True,
    'axes.grid.axis': 'y',
    'grid.linestyle': '--',
    'grid.linewidth': 0.75,
    'grid.alpha': 0.3,
    'grid.color': 'black',
}
plt.rcParams.update(params)

# Create figure
x_indices = np.arange(len(plot_workloads))
width = 0.6  # Width of the bars

fig, ax = plt.subplots()

# Colors mapping to the palette:
# Use #52688F for standard workload bars, and #262f40 for the Average bar
colors_list = ["#8C9EBC"] * (len(plot_workloads) - 1) + ['#262f40']   #86A4DA (GOOD COLOUR)

# Draw bars
rects = ax.bar(x_indices, plot_data, width, color=colors_list, edgecolor='black', linewidth=0.5)

# Labeling and details
ax.set_ylabel('Speedup over \nbaseline', fontsize=4.0 * scale)
#ax.set_xlabel('SPEC Workload')  
ax.set_xticks(x_indices)
ax.set_xticklabels(plot_workloads, rotation=90)


# Baseline reference line at y = 1.0
ax.axhline(y=1.0, color='black', linewidth=0.65, linestyle='--', zorder=5)

# Adjust limits (set y limit to 100 as requested)
ylim_max = 1.10
ax.set_xlim(-1.0, len(plot_workloads))
ax.set_ylim(0.96,ylim_max)

# Set y-axis ticks (major ticks every 10, minor ticks every 2)
from matplotlib.ticker import MultipleLocator
ax.yaxis.set_major_locator(MultipleLocator(0.04))
ax.yaxis.set_minor_locator(MultipleLocator(0.02))
ax.tick_params(which='minor', length=2, color='black')

# Annotate bars that exceed the y-limit of 100 using arrows with 90-degree rotated labels

for rect in rects:
    height = rect.get_height()
    if height > ylim_max:
        bar_x = rect.get_x() + rect.get_width() / 2.0
        ax.annotate(
            f'{height:.2f}',
            xy=(bar_x, ylim_max),
            xytext=(0, 10),
            textcoords='offset points',
            arrowprops=dict(arrowstyle="->", color='black', lw=0.5, shrinkA=0, shrinkB=1),
            ha='center',
            va='bottom',
            fontsize=3.0 * scale,
            color='black',
            rotation=90
        )
out_name = 'Speedup_Bingo_over_no_prefetching'
sample_dir = "../plots/cache_sensitivity/without_llc/"
os.makedirs(sample_dir, exist_ok=True)

#plt.savefig(os.path.join(sample_dir, f'{out_name}.svg'), bbox_inches='tight')
plt.savefig(os.path.join(sample_dir, f'{out_name}.png'), bbox_inches='tight')
#plt.savefig(os.path.join(sample_dir, f'{out_name}.pdf'), bbox_inches='tight')
plt.close()

print(f"Saved: {out_name}.png / .pdf")
print("Calculated Average: {:.4f}".format(avg_val))