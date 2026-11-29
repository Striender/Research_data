import matplotlib.pyplot as plt
import numpy as np
import os
from matplotlib.ticker import MultipleLocator
from collections import defaultdict

# AI/ML Workloads — final order: 15M → 42M → 110M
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

data_baseline = [
1.023787058  ,
1.009202538  ,
1.195451923,
1.03819477,
1.065742031,
1.035798506,
1.013663611,
1.066686576,
1.070624581,
1.065656227,
1.005777456,
1.061377489,
1.008257175,
1.114224185,
1.003823444,
1.032214364,
1.040246044,
1.027363011,
1.027476179,
1.046557833,
1.040365293,
1.030905837,
1.027447423,
1.036497014,
1.039441645,
1.027238972,
1.038703686,
1.028418328,
1.031334513,
1.039983068,
1.049263404,
1.057485503,
1.057287246,
1.044,
1.042998135,
1.044243449,
1.035720631,
1.035233585,
1.035943245,
1.011730481,
1.005310077,
1.30288862,
1.028797089,
0.8449009735,
1.305067782,
1.056769666,
0.9027852152,
1.006116261,
1.281701106,
1.12840128,
1.004737404,
1.003299289,
0.8301415657,
1.008590933,
1.005335142,
1.099769176,
1.005082404,
1.007571271,
1.128237674,
1.007508668,
1.012175179,
1.012426769,
1.012872995,
1.061906644,
1.164269038,
1.003046054,
1.081044023,
1.001493101,
1.041739293

]

data_prefetcher = [ 
1.039097995  ,
1.019260702,
1.228838931,
1.072303797,
1.102610835,
1.061255221,
1.04592559,
1.158712215,
1.130887998,
1.099273354,
1.027589224,
1.059077285,
1.029377696,
1.123976023,
1.009643307,
1.022226845,
1.026742522,
1.050640873,
1.048060463,
1.100078515,
1.004225234,
1.044942997,
1.059095003,
1.033677468,
0.9991690538,
1.050026428,
1.002248881,
1.06383147,
1.042039774,
1.027768242,
0.964548174,
0.9727480474,
0.9744975083,
0.952416905,
0.9592368883,
0.9596416211,
1.055636488,
1.056742911,
1.037032554,
1.039399913,
1.027124683,
1.302288232,
1.087432716,
0.9007625256,
1.30310341,
1.062531424,
0.9359381375,
1.028041207,
1.279620198,
1.138121347,
1.02528254,
1.023888672,
0.8645053015,
1.028665368,
1.011391849,
1.091690353,
1.027804353,
1.021519387,
1.097417794,
1.026270431,
1.039933216,
1.039247381,
1.043038713,
1.104790358,
1.209379891,
1.00530403,
1.12230884,
0.9994339344,
1.050090775
]

# Calcula,te averages
avg_baseline   = np.mean(data_baseline)
avg_prefetcher = np.mean(data_prefetcher)

plot_workloads  = workloads #+ ["Average"]
plot_baseline   = data_baseline  #+ [avg_baseline]
plot_prefetcher = data_prefetcher #+ [avg_prefetcher]

# Figure parameters — exact Thesis.ipynb style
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
    'legend.fontsize': 3.0 * scale,
    'xtick.labelsize': 3.0 * scale,
    'ytick.labelsize': 3.0 * scale,
    'text.usetex': False,
    'font.family': 'serif',
    #'font.serif': ['Times', 'Times New Roman', 'Liberation Serif'],
    'patch.linewidth': 0.5,
    'patch.edgecolor': 'black',
    'figure.figsize': [fig_width, fig_width * golden_mean * 0.80],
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

# Grouped bar setup — 2 bars
n = len(plot_workloads)
x = np.arange(n)
bar_width = 0.27

fig, ax = plt.subplots()

color_baseline   = '#8C9EBC'
color_prefetcher = '#394761'

bars1 = ax.bar(x - bar_width/2, plot_baseline,   bar_width, label='With LLC', color=color_baseline,   edgecolor='black', linewidth=0.5)
bars2 = ax.bar(x + bar_width/2, plot_prefetcher, bar_width, label='Without LLC', color=color_prefetcher, edgecolor='black', linewidth=0.5)

ax.set_ylabel('Speedup', fontsize=3 * scale)
ax.set_xticks(x)
ax.set_xticklabels(plot_workloads, rotation=90)
ax.set_xlim(-1.0, n)

#ax.axhline(y=1.0, color='black', linewidth=0.65, linestyle='--', zorder=5)


ax.set_ylim(0.8,1.3)
ax.yaxis.set_major_locator(MultipleLocator(0.1))
ax.yaxis.set_minor_locator(MultipleLocator(0.05))
ax.tick_params(which='minor', length=2, color='black')

# ── Collision-safe annotations for bars exceeding ylim ───────────────────────
ylim_max = ax.get_ylim()[1]

# Collect all bars that exceed the y limit
overflow_bars = []
for rect in list(bars1) + list(bars2):
    height = rect.get_height()
    if height > ylim_max:
        bar_x = rect.get_x() + rect.get_width() / 2.0
        overflow_bars.append((bar_x, height))

# Sort left-to-right so stacking order is consistent within each group
overflow_bars.sort(key=lambda t: t[0])

# Track stagger level per x-group (identified by rounded bar_x)
stagger_count = defaultdict(int)
text_step_pts = 12   # vertical gap in points between stacked labels

for bar_x, height in overflow_bars:
    group_key = round(bar_x)
    level = stagger_count[group_key]
    stagger_count[group_key] += 1

    y_offset = 8 + level * text_step_pts  # 1st: 8pt, 2nd: 22pt, 3rd: 36pt …

    ax.annotate(
        f'{height:.2f}',
        xy=(bar_x, ylim_max),
        xytext=(0, y_offset),
        textcoords='offset points',
        arrowprops=dict(
            arrowstyle="->",
            color='black',
            lw=0.4,
            shrinkA=0,
            shrinkB=1
        ),
        
        ha='center',
        va='bottom',
        fontsize=2 * scale,
        color='black',
        rotation=90,
        clip_on=False
    )
# ───────────────────────────────────────────────────────────────────────────

ax.legend(
    loc='lower center', bbox_to_anchor=(0.40, 1.02), ncol=2,
    frameon=True, facecolor='white', edgecolor='black', title_fontsize=3.0 * scale, framealpha=1.0, fancybox=False)
    

out_name = "Speedup_of_8KB_L1D_without_LLC_over_8KB_L1D_with_LLC"
root_dir = "../plots/cache_sensitivity/without_llc/"
os.makedirs(root_dir, exist_ok=True)

out_png = os.path.join(root_dir, f'{out_name}.png')
out_svg = os.path.join(root_dir, f'{out_name}.svg')

plt.savefig(out_png, bbox_inches='tight')
#plt.savefig(out_svg, bbox_inches='tight')
plt.close()

print(f"Saved: {out_name}.png ")
print(f"Average Baseline:   {avg_baseline:.4f}")
print(f"Average Prefetcher: {avg_prefetcher:.4f}")
